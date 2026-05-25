#include "persistence/medical_record_importer.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

#include "app/runtime/runtime_codec.h"
#include "app/runtime/runtime_lookup.h"
#include "app/runtime/runtime_state_internal.h"
#include "core/time_utils.h"

namespace hospital::persistence {

using namespace std;

namespace {

enum class ImportSection {
    kUnknown,
    kRegistration,
    kConsultation,
    kExam
};

struct PendingImportRow {
    int line_number = 0;
    vector<string> fields;
};

void AddWarning(MedicalRecordImportSummary* summary, int line_number, const string& message) {
    if (summary == nullptr) {
        return;
    }
    ++summary->warning_count;
    summary->warnings.push_back({line_number, message});
}

string StripUtf8Bom(string value) {
    if (value.size() >= 3 &&
        static_cast<unsigned char>(value[0]) == 0xEF &&
        static_cast<unsigned char>(value[1]) == 0xBB &&
        static_cast<unsigned char>(value[2]) == 0xBF) {
        value.erase(0, 3);
    }
    return value;
}

ImportSection DetectSectionHeader(const vector<string>& fields) {
    if (fields.empty()) {
        return ImportSection::kUnknown;
    }

    const string first = StripUtf8Bom(fields[0]);

    if (first == "挂号ID") {
        return ImportSection::kRegistration;
    }
    if (first == "就诊ID") {
        return ImportSection::kConsultation;
    }
    if (first == "检查ID") {
        return ImportSection::kExam;
    }

    return ImportSection::kUnknown;
}

bool PatientExists(const app::runtime::RuntimeState& state, const string& patient_id) {
    return app::runtime::FindById(state.patients, patient_id) != nullptr;
}

bool DoctorExists(const app::runtime::RuntimeState& state, const string& doctor_id) {
    return app::runtime::FindById(state.doctors, doctor_id) != nullptr;
}

bool DepartmentExists(const app::runtime::RuntimeState& state, const string& department) {
    if (department.empty()) {
        return false;
    }
    for (const auto& doctor : state.doctors) {
        if (doctor.department == department) {
            return true;
        }
    }
    return false;
}

domain::Registration* FindRegistrationById(app::runtime::RuntimeState* state, const string& id) {
    return app::runtime::FindById(&state->registrations, id);
}

domain::Consultation* FindConsultationById(app::runtime::RuntimeState* state, const string& id) {
    return app::runtime::FindById(&state->consultations, id);
}

domain::ExamRecord* FindExamById(app::runtime::RuntimeState* state, const string& id) {
    return app::runtime::FindById(&state->exams, id);
}

bool ExamItemNameExists(const domain::Consultation& consultation, const string& item_name) {
    return find(consultation.exam_items.begin(),
                consultation.exam_items.end(),
                item_name) != consultation.exam_items.end();
}

bool ParseExamItemsToken(const string& token,
                         core::LinkedList<domain::ExamItem>* items,
                         int* total_fee) {
    if (items == nullptr || total_fee == nullptr || token.empty()) {
        return false;
    }

    *total_fee = 0;
    for (const string& item_token : app::runtime::SplitFields(token, ',')) {
        if (item_token.empty()) {
            continue;
        }

        domain::ExamItem item;
        if (!app::runtime::detail::ParseExamItemToken(item_token, &item)) {
            return false;
        }

        *total_fee += item.fee_cents;
        items->push_back(item);
    }

    return *total_fee > 0;
}

template <typename T, typename Less>
void SortLinkedList(core::LinkedList<T>* list, Less less) {
    if (list == nullptr) {
        return;
    }

    vector<T> items;
    for (const auto& item : *list) {
        items.push_back(item);
    }

    sort(items.begin(), items.end(), less);

    list->clear();
    for (const auto& item : items) {
        list->push_back(item);
    }
}

void SortImportedCoreLists(app::runtime::RuntimeState* state) {
    if (state == nullptr) {
        return;
    }

    SortLinkedList(&state->registrations,
                   [](const domain::Registration& a, const domain::Registration& b) {
                       return a.id < b.id;
                   });

    SortLinkedList(&state->consultations,
                   [](const domain::Consultation& a, const domain::Consultation& b) {
                       return a.id < b.id;
                   });

    SortLinkedList(&state->exams,
                   [](const domain::ExamRecord& a, const domain::ExamRecord& b) {
                       return a.id < b.id;
                   });
}

core::OperationResult ImportRuntimeRegistration(const vector<string>& fields,
                                                app::runtime::RuntimeState* state,
                                                MedicalRecordImportSummary* summary,
                                                int line_number) {
    // runtime 格式：
    // 挂号ID|患者ID|医生ID|日期|时段|开始小时|结束小时|是否急诊|挂号状态|科室|创建时间|挂号时间|来源挂号ID|状态备注|是否有效
    if (fields.size() != 15) {
        AddWarning(summary, line_number, "挂号记录字段数量不匹配，应为15列");
        ++summary->skipped_count;
        return {core::ErrorCode::kParseFailure, "已跳过"};
    }

    const string registration_id = StripUtf8Bom(fields[0]);

    if (registration_id.empty()) {
        AddWarning(summary, line_number, "挂号ID不能为空");
        ++summary->skipped_count;
        return {core::ErrorCode::kInvalidInput, "已跳过"};
    }

    if (FindRegistrationById(state, registration_id) != nullptr) {
        AddWarning(summary, line_number, "挂号ID已存在，跳过重复导入：" + registration_id);
        ++summary->skipped_count;
        return {core::ErrorCode::kAlreadyExists, "已跳过"};
    }

    const string& patient_id = fields[1];
    const string& doctor_id = fields[2];
    const string& department = fields[9];

    if (!PatientExists(*state, patient_id)) {
        AddWarning(summary, line_number, "患者编号不存在：" + patient_id);
        ++summary->skipped_count;
        return {core::ErrorCode::kNotFound, "已跳过"};
    }

    if (!DoctorExists(*state, doctor_id)) {
        AddWarning(summary, line_number, "医生编号不存在：" + doctor_id);
        ++summary->skipped_count;
        return {core::ErrorCode::kNotFound, "已跳过"};
    }

    if (!DepartmentExists(*state, department)) {
        AddWarning(summary, line_number, "科室不存在：" + department);
        ++summary->skipped_count;
        return {core::ErrorCode::kNotFound, "已跳过"};
    }

    const auto slot = app::runtime::ParseTimeSlotToken(fields[4]);
    const auto slot_start_hour = app::runtime::ParseIntToken(fields[5]);
    const auto slot_end_hour = app::runtime::ParseIntToken(fields[6]);
    const auto emergency = app::runtime::ParseBoolToken(fields[7]);
    const auto status = app::runtime::ParseRegistrationStatusToken(fields[8]);
    const auto created_at = core::NormalizeToSecondTimestamp(fields[10]);
    const auto registered_at = core::NormalizeToSecondTimestamp(fields[11]);
    const auto active = app::runtime::ParseBoolToken(fields[14]);

    if (!slot.has_value() ||
        !slot_start_hour.has_value() ||
        !slot_end_hour.has_value() ||
        !core::IsValidHourSlot(slot_start_hour.value(), slot_end_hour.value()) ||
        !emergency.has_value() ||
        !status.has_value() ||
        !created_at.has_value() ||
        !registered_at.has_value() ||
        !active.has_value()) {
        AddWarning(summary, line_number, "挂号记录格式无效");
        ++summary->skipped_count;
        return {core::ErrorCode::kParseFailure, "已跳过"};
    }

    domain::Registration registration;
    registration.id = registration_id;
    registration.patient_id = patient_id;
    registration.doctor_id = doctor_id;
    registration.date = fields[3];
    registration.slot = slot.value();
    registration.slot_start_hour = slot_start_hour.value();
    registration.slot_end_hour = slot_end_hour.value();
    registration.emergency = emergency.value();
    registration.status = status.value();
    registration.department = department;
    registration.created_at = created_at.value();
    registration.registered_at = registered_at.value();
    registration.source_registration_id = fields[12];
    registration.status_note = fields[13];
    registration.active = active.value();

    state->registrations.push_back(registration);

    ++summary->imported_count;
    return {core::ErrorCode::kOk, registration_id};
}

core::OperationResult ImportRuntimeConsultation(const vector<string>& fields,
                                                app::runtime::RuntimeState* state,
                                                MedicalRecordImportSummary* summary,
                                                int line_number) {
    // runtime 格式：
    // 就诊ID|挂号ID|患者ID|医生ID|创建时间|主诉|诊断|医嘱|检查项目|处方ID|来源就诊ID|状态备注|是否有效
    if (fields.size() != 13) {
        AddWarning(summary, line_number, "看诊记录字段数量不匹配，应为13列");
        ++summary->skipped_count;
        return {core::ErrorCode::kParseFailure, "已跳过"};
    }

    const string consultation_id = StripUtf8Bom(fields[0]);

    if (consultation_id.empty()) {
        AddWarning(summary, line_number, "就诊ID不能为空");
        ++summary->skipped_count;
        return {core::ErrorCode::kInvalidInput, "已跳过"};
    }

    if (FindConsultationById(state, consultation_id) != nullptr) {
        AddWarning(summary, line_number, "就诊ID已存在，跳过重复导入：" + consultation_id);
        ++summary->skipped_count;
        return {core::ErrorCode::kAlreadyExists, "已跳过"};
    }

    const string& registration_id = fields[1];
    const string& patient_id = fields[2];
    const string& doctor_id = fields[3];

    domain::Registration* registration = FindRegistrationById(state, registration_id);
    if (registration == nullptr) {
        AddWarning(summary, line_number, "看诊记录缺少对应挂号ID：" + registration_id);
        ++summary->skipped_count;
        return {core::ErrorCode::kNotFound, "已跳过"};
    }

    if (registration->patient_id != patient_id || registration->doctor_id != doctor_id) {
        AddWarning(summary, line_number, "看诊记录与挂号ID对应的患者或医生不一致");
        ++summary->skipped_count;
        return {core::ErrorCode::kConflict, "已跳过"};
    }

    const auto created_at = core::NormalizeToSecondTimestamp(fields[4]);
    const auto active = app::runtime::ParseBoolToken(fields[12]);

    if (!created_at.has_value() || !active.has_value()) {
        AddWarning(summary, line_number, "看诊记录格式无效");
        ++summary->skipped_count;
        return {core::ErrorCode::kParseFailure, "已跳过"};
    }

    domain::Consultation consultation;
    consultation.id = consultation_id;
    consultation.registration_id = registration_id;
    consultation.patient_id = patient_id;
    consultation.doctor_id = doctor_id;
    consultation.created_at = created_at.value();
    consultation.chief_complaint = fields[5];
    consultation.diagnosis = fields[6];
    consultation.advice = fields[7];

    if (!fields[8].empty()) {
        consultation.exam_items = app::runtime::SplitFields(fields[8], ',');
    }

    consultation.prescription_id = fields[9];
    consultation.source_consultation_id = fields[10];
    consultation.status_note = fields[11];
    consultation.active = active.value();

    state->consultations.push_back(consultation);

    ++summary->imported_count;
    return {core::ErrorCode::kOk, consultation_id};
}

core::OperationResult ImportRuntimeExam(const vector<string>& fields,
                                        app::runtime::RuntimeState* state,
                                        MedicalRecordImportSummary* summary,
                                        int line_number) {
    // runtime 格式：
    // 检查ID|就诊ID|患者ID|医生ID|创建时间|检查项|总费用分|状态备注|是否有效
    if (fields.size() != 9) {
        AddWarning(summary, line_number, "检查记录字段数量不匹配，应为9列");
        ++summary->skipped_count;
        return {core::ErrorCode::kParseFailure, "已跳过"};
    }

    const string exam_id = StripUtf8Bom(fields[0]);

    if (exam_id.empty()) {
        AddWarning(summary, line_number, "检查ID不能为空");
        ++summary->skipped_count;
        return {core::ErrorCode::kInvalidInput, "已跳过"};
    }

    if (FindExamById(state, exam_id) != nullptr) {
        AddWarning(summary, line_number, "检查ID已存在，跳过重复导入：" + exam_id);
        ++summary->skipped_count;
        return {core::ErrorCode::kAlreadyExists, "已跳过"};
    }

    const string& consultation_id = fields[1];
    const string& patient_id = fields[2];
    const string& doctor_id = fields[3];

    domain::Consultation* consultation = FindConsultationById(state, consultation_id);
    if (consultation == nullptr) {
        AddWarning(summary, line_number, "检查记录缺少对应就诊ID：" + consultation_id);
        ++summary->skipped_count;
        return {core::ErrorCode::kNotFound, "已跳过"};
    }

    if (consultation->patient_id != patient_id || consultation->doctor_id != doctor_id) {
        AddWarning(summary, line_number, "检查记录与就诊ID对应的患者或医生不一致");
        ++summary->skipped_count;
        return {core::ErrorCode::kConflict, "已跳过"};
    }

    const auto created_at = core::NormalizeToSecondTimestamp(fields[4]);
    const auto total_fee = app::runtime::ParseIntToken(fields[6]);
    const auto active = app::runtime::ParseBoolToken(fields[8]);

    if (!created_at.has_value() || !total_fee.has_value() || !active.has_value()) {
        AddWarning(summary, line_number, "检查记录格式无效");
        ++summary->skipped_count;
        return {core::ErrorCode::kParseFailure, "已跳过"};
    }

    core::LinkedList<domain::ExamItem> exam_items;
    int calculated_total_fee = 0;
    if (!ParseExamItemsToken(fields[5], &exam_items, &calculated_total_fee)) {
        AddWarning(summary, line_number, "检查项目格式无效，应为 项目名:金额分");
        ++summary->skipped_count;
        return {core::ErrorCode::kParseFailure, "已跳过"};
    }

    if (calculated_total_fee != total_fee.value()) {
        AddWarning(summary, line_number, "检查项目金额合计与总费用分不一致");
        ++summary->skipped_count;
        return {core::ErrorCode::kConflict, "已跳过"};
    }

    domain::ExamRecord exam;
    exam.id = exam_id;
    exam.consultation_id = consultation_id;
    exam.patient_id = patient_id;
    exam.doctor_id = doctor_id;
    exam.created_at = created_at.value();
    exam.items = exam_items;
    exam.total_fee_cents = total_fee.value();
    exam.status_note = fields[7];
    exam.active = active.value();

    state->exams.push_back(exam);

    if (exam.active) {
        for (const auto& item : exam.items) {
            if (!ExamItemNameExists(*consultation, item.name)) {
                consultation->exam_items.push_back(item.name);
            }
        }
    }

    ++summary->imported_count;
    return {core::ErrorCode::kOk, exam_id};
}

}  // 匿名命名空间

core::OperationResult ImportMedicalRecordsFromFile(const string& path,
                                                   app::runtime::RuntimeState* state,
                                                   MedicalRecordImportSummary* summary) {
    if (state == nullptr || summary == nullptr) {
        return {core::ErrorCode::kInvalidInput, "导入运行状态未初始化"};
    }

    *summary = {};

    ifstream input(path);
    if (!input.is_open()) {
        return {core::ErrorCode::kNotFound, "导入文件不存在"};
    }

    vector<PendingImportRow> registration_rows;
    vector<PendingImportRow> consultation_rows;
    vector<PendingImportRow> exam_rows;

    ImportSection current_section = ImportSection::kUnknown;

    string line;
    int line_number = 0;

    while (getline(input, line)) {
        ++line_number;

        if (line.empty()) {
            continue;
        }

        ++summary->total_lines;

        const auto fields = app::runtime::SplitFields(line, '|');
        if (fields.empty()) {
            continue;
        }

        const ImportSection header_section = DetectSectionHeader(fields);
        if (header_section != ImportSection::kUnknown) {
            current_section = header_section;
            continue;
        }

        switch (current_section) {
            case ImportSection::kRegistration:
                registration_rows.push_back({line_number, fields});
                break;
            case ImportSection::kConsultation:
                consultation_rows.push_back({line_number, fields});
                break;
            case ImportSection::kExam:
                exam_rows.push_back({line_number, fields});
                break;
            case ImportSection::kUnknown:
            default:
                AddWarning(summary, line_number, "未识别表头，无法判断该行属于挂号、就诊还是检查");
                ++summary->skipped_count;
                break;
        }
    }

    sort(registration_rows.begin(), registration_rows.end(),
         [](const PendingImportRow& a, const PendingImportRow& b) {
             if (a.fields.empty() || b.fields.empty()) {
                 return a.line_number < b.line_number;
             }
             return StripUtf8Bom(a.fields[0]) < StripUtf8Bom(b.fields[0]);
         });

    sort(consultation_rows.begin(), consultation_rows.end(),
         [](const PendingImportRow& a, const PendingImportRow& b) {
             if (a.fields.empty() || b.fields.empty()) {
                 return a.line_number < b.line_number;
             }
             return StripUtf8Bom(a.fields[0]) < StripUtf8Bom(b.fields[0]);
         });

    sort(exam_rows.begin(), exam_rows.end(),
         [](const PendingImportRow& a, const PendingImportRow& b) {
             if (a.fields.empty() || b.fields.empty()) {
                 return a.line_number < b.line_number;
             }
             return StripUtf8Bom(a.fields[0]) < StripUtf8Bom(b.fields[0]);
         });

    // 按业务依赖顺序导入：
    // 先挂号，再就诊，最后检查。
    for (const auto& row : registration_rows) {
        ImportRuntimeRegistration(row.fields, state, summary, row.line_number);
    }

    for (const auto& row : consultation_rows) {
        ImportRuntimeConsultation(row.fields, state, summary, row.line_number);
    }

    for (const auto& row : exam_rows) {
        ImportRuntimeExam(row.fields, state, summary, row.line_number);
    }

    // 导入完成后按 ID 排序。
    SortImportedCoreLists(state);

    app::runtime::detail::RefreshPatientMedicalRecordIndexes(state);
    return {core::ErrorCode::kOk, "诊疗记录导入完成"};
}

string FormatMedicalRecordImportSummary(const MedicalRecordImportSummary& summary) {
    ostringstream oss;
    oss << "总行数=" << summary.total_lines
        << " 已导入=" << summary.imported_count
        << " 已跳过=" << summary.skipped_count
        << " 警告数=" << summary.warning_count;

    for (const auto& warning : summary.warnings) {
        oss << "\nline " << warning.line_number << ": " << warning.message;
    }

    return oss.str();
}

}  // namespace hospital::persistence