#include "app/runtime/console_features.h"

#include <algorithm>
#include <iomanip>
#include <istream>
#include <map>
#include <ostream>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/runtime/console_io.h"
#include "app/runtime/console_menu_helpers.h"
#include "app/runtime/console_patient.h"
#include "app/runtime/runtime_codec.h"
#include "app/runtime/runtime_lookup.h"
#include "core/time_utils.h"
#include "modules/auth/password_hash.h"

namespace hospital::app::runtime {

using namespace std;

namespace {

struct DepartmentOption {
    string code;
    string name_cn;
    string id_prefix;
};

const vector<DepartmentOption>& DepartmentOptions() {
    static const vector<DepartmentOption> options = {
        {"INTERNAL", "内科", "NK"},
        {"SURGERY", "外科", "WK"},
        {"ORTHOPEDICS", "骨科", "GK"},
        {"PEDIATRICS", "儿科", "EK"},
        {"EMERGENCY", "急诊科", "JZ"},
        {"CARDIO", "心内科", "XK"},
    };
    return options;
}

string DepartmentDisplayName(const string& code) {
    for (const auto& option : DepartmentOptions()) {
        if (option.code == code) {
            return option.name_cn + "（" + option.code + "）";
        }
    }
    return code;
}

string TitleDisplayName(const string& title) {
    if (title == "Chief Physician") return "主任医师";
    if (title == "Attending Physician") return "主治医师";
    if (title == "Resident") return "住院医师";
    return title;
}

void AppendAuditWarning(ostream& out, const core::OperationResult& result) {
    if (!result.Ok()) {
        out << "警告：写入审计日志失败：" << LocalizeConsoleMessage(result.message) << "\n";
    }
}

domain::Account* FindAccount(vector<domain::Account>* accounts, const string& account_id) {
    if (accounts == nullptr) {
        return nullptr;
    }
    for (auto& account : *accounts) {
        if (account.id == account_id) {
            return &account;
        }
    }
    return nullptr;
}

const DepartmentOption* FindDepartmentOption(const string& code) {
    for (const auto& option : DepartmentOptions()) {
        if (option.code == code) {
            return &option;
        }
    }
    return nullptr;
}

string NextDoctorId(const core::LinkedList<domain::Doctor>& doctors, const string& prefix) {
    int max_suffix = 0;
    for (const auto& doctor : doctors) {
        if (doctor.id.rfind(prefix, 0) != 0 || doctor.id.size() <= prefix.size()) {
            continue;
        }
        const auto suffix = ParseIntToken(doctor.id.substr(prefix.size()));
        if (suffix.has_value()) {
            max_suffix = max(max_suffix, suffix.value());
        }
    }

    ostringstream oss;
    oss << prefix << setw(3) << setfill('0') << (max_suffix + 1);
    return oss.str();
}

bool PersistDoctorAndPasswordChanges(RuntimeState& s, const vector<domain::Account>& accounts) {
    if (!SaveAccountPasswords(accounts)) {
        return false;
    }
    return s.PersistIfEnabled().Ok();
}

void PrintDoctorList(const RuntimeState& s, ostream& out) {
    out << "[医生列表]\n";
    if (s.doctors.empty()) {
        out << "暂无医生数据。\n";
        return;
    }

    for (const auto& doctor : s.doctors) {
        out << doctor.id
            << " | 姓名：" << doctor.name
            << " | 科室：" << DepartmentDisplayName(doctor.department)
            << " | 职称：" << TitleDisplayName(doctor.title)
            << "\n";
    }
}

optional<string> SelectDepartmentCode(istream& in, ostream& out) {
    out << "请选择科室：\n";
    vector<int> allowed;
    for (size_t i = 0; i < DepartmentOptions().size(); ++i) {
        allowed.push_back(static_cast<int>(i + 1));
        out << (i + 1) << ". " << DepartmentOptions()[i].name_cn << "（" << DepartmentOptions()[i].code << "）\n";
    }
    const auto choice = ReadMenuChoice(in, out, allowed, "请输入科室编号：");
    if (!choice.has_value()) {
        return nullopt;
    }
    return DepartmentOptions()[static_cast<size_t>(choice.value() - 1)].code;
}

void PrintDoctorSchedulesByDoctor(const RuntimeState& s, ostream& out, const string& doctor_id) {
    vector<domain::DoctorHourScheduleSlot> slots;
    for (const auto& slot : s.doctor_schedule_slots) {
        if (slot.doctor_id == doctor_id) {
            slots.push_back(slot);
        }
    }
    sort(slots.begin(), slots.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.date != rhs.date) return lhs.date < rhs.date;
        return lhs.start_hour < rhs.start_hour;
    });

    if (slots.empty()) {
        out << "该医生暂无排班。\n";
        return;
    }
    for (const auto& slot : slots) {
        out << slot.doctor_id
            << " | 科室：" << DepartmentDisplayName(slot.department_code)
            << " | 日期：" << slot.date
            << " | 时段：" << slot.start_hour << ":00-" << slot.end_hour << ":00"
            << " | 容量：" << slot.capacity
            << " | 状态：" << (slot.active ? "启用" : "已停用")
            << "\n";
    }
}

void PrintDoctorSchedulesByDate(const RuntimeState& s, ostream& out, const string& date) {
    vector<domain::DoctorHourScheduleSlot> slots;
    for (const auto& slot : s.doctor_schedule_slots) {
        if (slot.date == date) {
            slots.push_back(slot);
        }
    }
    sort(slots.begin(), slots.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.department_code != rhs.department_code) return lhs.department_code < rhs.department_code;
        if (lhs.doctor_id != rhs.doctor_id) return lhs.doctor_id < rhs.doctor_id;
        return lhs.start_hour < rhs.start_hour;
    });

    if (slots.empty()) {
        out << "该日期暂无排班。\n";
        return;
    }
    for (const auto& slot : slots) {
        const auto* doctor = FindById(s.doctors, slot.doctor_id);
        out << slot.date
            << " | 医生：" << slot.doctor_id << (doctor != nullptr ? (" " + doctor->name) : "")
            << " | 科室：" << DepartmentDisplayName(slot.department_code)
            << " | 时段：" << slot.start_hour << ":00-" << slot.end_hour << ":00"
            << " | 容量：" << slot.capacity
            << " | 状态：" << (slot.active ? "启用" : "已停用")
            << "\n";
    }
}

bool HandleAddDoctor(RuntimeState& s,
                     vector<domain::Account>* accounts,
                     istream& in,
                     ostream& out,
                     const domain::Account& operator_account) {
    const string name = ReadRequiredText(in, out, "请输入医生姓名：");
    if (name.empty()) {
        return false;
    }
    const auto department_code = SelectDepartmentCode(in, out);
    if (!department_code.has_value()) {
        return false;
    }
    const string title = ReadRequiredText(in, out, "请输入职称：");
    if (title.empty()) {
        return false;
    }
    const string password = ReadRequiredText(in, out, "请输入初始密码：");
    if (password.empty()) {
        return false;
    }

    const auto* option = FindDepartmentOption(department_code.value());
    if (option == nullptr) {
        out << "新增医生失败：无效科室。\n";
        return true;
    }

    domain::Doctor doctor;
    doctor.id = NextDoctorId(s.doctors, option->id_prefix);
    doctor.name = name;
    doctor.department = department_code.value();
    doctor.title = title;
    s.doctors.push_back(doctor);

    if (accounts == nullptr) {
        out << "新增医生失败：账号存储未初始化。\n";
        return true;
    }
    accounts->push_back({doctor.id, doctor.name, core::Role::kDoctor, doctor.department, modules::auth::Md5Hex(password)});

    if (!PersistDoctorAndPasswordChanges(s, *accounts)) {
        AppendAuditWarning(out,
                           s.AppendAuditLog(&operator_account, "CREATE_DOCTOR", "DOCTOR", doctor.id, false, "persist failed"));
        out << "新增医生失败：保存医生数据或账号密码失败。\n";
        return true;
    }

    AppendAuditWarning(out,
                       s.AppendAuditLog(&operator_account, "CREATE_DOCTOR", "DOCTOR", doctor.id, true, "doctor created"));
    out << "新增医生成功：\n";
    out << "医生ID：" << doctor.id << "\n";
    out << "姓名：" << doctor.name << "\n";
    out << "科室：" << DepartmentDisplayName(doctor.department) << "\n";
    out << "职称：" << TitleDisplayName(doctor.title) << "\n";
    return true;
}

bool HandleResetDoctorPassword(RuntimeState& s,
                               vector<domain::Account>* accounts,
                               istream& in,
                               ostream& out,
                               const domain::Account& operator_account) {
    const string doctor_id = ReadRequiredText(in, out, "请输入医生ID：");
    if (doctor_id.empty()) {
        return false;
    }
    if (FindById(s.doctors, doctor_id) == nullptr) {
        out << "重置密码失败：未找到该医生。\n";
        return true;
    }
    auto* account = FindAccount(accounts, doctor_id);
    if (account == nullptr) {
        out << "重置密码失败：未找到该医生账号。\n";
        return true;
    }

    const string password = ReadRequiredText(in, out, "请输入新密码：");
    if (password.empty()) {
        return false;
    }
    const string confirm_password = ReadRequiredText(in, out, "请再次输入新密码：");
    if (confirm_password.empty()) {
        return false;
    }
    if (password != confirm_password) {
        out << "重置密码失败：两次输入的新密码不一致。\n";
        return true;
    }

    account->password_md5 = modules::auth::Md5Hex(password);
    if (!PersistDoctorAndPasswordChanges(s, *accounts)) {
        AppendAuditWarning(out,
                           s.AppendAuditLog(&operator_account, "RESET_DOCTOR_PASSWORD", "ACCOUNT", doctor_id, false, "persist failed"));
        out << "重置密码失败：保存账号密码失败。\n";
        return true;
    }

    AppendAuditWarning(out,
                       s.AppendAuditLog(&operator_account, "RESET_DOCTOR_PASSWORD", "ACCOUNT", doctor_id, true, "password reset"));
    out << "重置密码成功。\n";
    return true;
}

bool HandleViewDoctorSchedule(RuntimeState& s, istream& in, ostream& out) {
    out << "[查看医生排班]\n"
        << "1. 按医生查看\n"
        << "2. 按日期查看\n"
        << "0. 返回\n";
    const auto choice = ReadMenuChoice(in, out, {0, 1, 2}, "请选择操作：");
    if (!choice.has_value()) {
        return false;
    }
    if (choice.value() == 0) {
        return true;
    }

    if (choice.value() == 1) {
        const string doctor_id = ReadRequiredText(in, out, "请输入医生ID：");
        if (doctor_id.empty()) {
            return false;
        }
        PrintDoctorSchedulesByDoctor(s, out, doctor_id);
        return true;
    }

    const string date = ReadRequiredText(in, out, "请输入日期（YYYY-MM-DD）：");
    if (date.empty()) {
        return false;
    }
    if (!core::IsValidDate(date)) {
        out << "查看排班失败：日期格式无效。\n";
        return true;
    }
    PrintDoctorSchedulesByDate(s, out, date);
    return true;
}

bool HandleAddDoctorSchedule(RuntimeState& s,
                             istream& in,
                             ostream& out,
                             const domain::Account& operator_account) {
    const string doctor_id = ReadRequiredText(in, out, "请输入医生ID：");
    if (doctor_id.empty()) {
        return false;
    }
    const auto* doctor = FindById(s.doctors, doctor_id);
    if (doctor == nullptr) {
        out << "新增排班失败：未找到该医生。\n";
        return true;
    }

    const string date = ReadRequiredText(in, out, "请输入排班日期（YYYY-MM-DD）：");
    if (date.empty()) {
        return false;
    }
    if (!core::IsValidDate(date)) {
        out << "新增排班失败：日期格式无效。\n";
        return true;
    }

    const string raw_slots = ReadRequiredText(in, out, "请输入同一天的多个时段，格式如 8-9,9-10,14-15：");
    if (raw_slots.empty()) {
        return false;
    }
    const auto capacity = ReadSignedInt(in, out, "请输入统一容量：");
    if (!capacity.has_value()) {
        return false;
    }
    if (capacity.value() <= 0) {
        out << "新增排班失败：容量必须大于 0。\n";
        return true;
    }

    vector<pair<int, int>> parsed_slots;
    set<int> seen_starts;
    for (const string& token : SplitFields(raw_slots, ',')) {
        const string trimmed = Trim(token);
        const size_t dash = trimmed.find('-');
        if (dash == string::npos) {
            out << "新增排班失败：时段格式无效，请使用 8-9 这种格式。\n";
            return true;
        }
        const auto start_hour = ParseIntToken(trimmed.substr(0, dash));
        const auto end_hour = ParseIntToken(trimmed.substr(dash + 1));
        if (!start_hour.has_value() || !end_hour.has_value() || !core::IsValidHourSlot(start_hour.value(), end_hour.value())) {
            out << "新增排班失败：存在无效时段 " << trimmed << "。\n";
            return true;
        }
        if (!seen_starts.insert(start_hour.value()).second) {
            out << "新增排班失败：存在重复开始小时 " << start_hour.value() << "。\n";
            return true;
        }
        parsed_slots.push_back({start_hour.value(), end_hour.value()});
    }

    vector<string> conflicts;
    for (const auto& slot : parsed_slots) {
        const auto existing = find_if(s.doctor_schedule_slots.begin(), s.doctor_schedule_slots.end(), [&](const domain::DoctorHourScheduleSlot& current) {
            return current.doctor_id == doctor_id && current.date == date && current.start_hour == slot.first;
        });
        if (existing != s.doctor_schedule_slots.end()) {
            conflicts.push_back(to_string(slot.first) + ":00-" + to_string(slot.second) + ":00");
        }
    }
    if (!conflicts.empty()) {
        out << "新增排班失败：以下时段已存在，未覆盖：";
        for (size_t i = 0; i < conflicts.size(); ++i) {
            if (i > 0) {
                out << "、";
            }
            out << conflicts[i];
        }
        out << "\n";
        return true;
    }

    for (const auto& slot : parsed_slots) {
        domain::DoctorHourScheduleSlot schedule_slot;
        schedule_slot.doctor_id = doctor_id;
        schedule_slot.department_code = doctor->department;
        schedule_slot.date = date;
        schedule_slot.start_hour = slot.first;
        schedule_slot.end_hour = slot.second;
        schedule_slot.capacity = capacity.value();
        schedule_slot.active = true;
        s.doctor_schedule_slots.push_back(schedule_slot);
        s.registration_service.SetDoctorHourSchedule(schedule_slot.doctor_id,
                                                     schedule_slot.department_code,
                                                     schedule_slot.date,
                                                     schedule_slot.start_hour,
                                                     schedule_slot.end_hour,
                                                     schedule_slot.capacity,
                                                     schedule_slot.active);
    }

    const auto persist_result = s.PersistIfEnabled();
    if (!persist_result.Ok()) {
        AppendAuditWarning(out,
                           s.AppendAuditLog(&operator_account, "ADD_DOCTOR_SCHEDULE", "DOCTOR", doctor_id, persist_result));
        out << "新增排班失败：" << LocalizeConsoleMessage(persist_result.message) << "\n";
        return true;
    }

    AppendAuditWarning(out,
                       s.AppendAuditLog(&operator_account, "ADD_DOCTOR_SCHEDULE", "DOCTOR", doctor_id, true, "schedule added"));
    out << "新增排班成功：共新增 " << parsed_slots.size() << " 个时段。\n";
    return true;
}

}  // namespace

bool RunDoctorManagementMenu(RuntimeState& s,
                             vector<domain::Account>* accounts,
                             istream& in,
                             ostream& out,
                             const domain::Account& account) {
    if (account.role != core::Role::kAdmin) {
        out << "医生管理仅对管理员账号开放。\n";
        return true;
    }

    while (true) {
        out << "\n[医生管理]\n"
            << "1. 查看医生列表\n"
            << "2. 新增医生\n"
            << "3. 重置医生密码\n"
            << "4. 查看医生排班\n"
            << "5. 新增医生排班\n"
            << "0. 返回\n";
        const auto choice = ReadMenuChoice(in, out, {0, 1, 2, 3, 4, 5}, "请选择操作：");
        if (!choice.has_value()) {
            return false;
        }
        if (choice.value() == 0) {
            return true;
        }

        if (choice.value() == 1) {
            PrintDoctorList(s, out);
            continue;
        }
        if (choice.value() == 2) {
            if (!HandleAddDoctor(s, accounts, in, out, account)) {
                return false;
            }
            continue;
        }
        if (choice.value() == 3) {
            if (!HandleResetDoctorPassword(s, accounts, in, out, account)) {
                return false;
            }
            continue;
        }
        if (choice.value() == 4) {
            if (!HandleViewDoctorSchedule(s, in, out)) {
                return false;
            }
            continue;
        }
        if (choice.value() == 5) {
            if (!HandleAddDoctorSchedule(s, in, out, account)) {
                return false;
            }
            continue;
        }
    }
}

}  // namespace hospital::app::runtime
