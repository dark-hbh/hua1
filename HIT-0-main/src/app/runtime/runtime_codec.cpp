#include "app/runtime/runtime_codec.h"

#include <sstream>

using namespace std;

namespace hospital::app::runtime {

string JoinFields(const vector<string>& fields, char delimiter) {
    ostringstream oss;
    for (size_t i = 0; i < fields.size(); ++i) {
        if (i > 0) {
            oss << delimiter;
        }
        oss << fields[i];
    }
    return oss.str();
}

string JoinExamItems(const core::LinkedList<domain::ExamItem>& items, char delimiter) {
    vector<string> tokens;
    for (const auto& item : items) {
        tokens.push_back(item.name + ":" + to_string(item.fee_cents));
    }
    return JoinFields(tokens, delimiter);
}

vector<string> SplitFields(const string& text, char delimiter) {
    vector<string> parts;
    string part;
    istringstream iss(text);
    while (getline(iss, part, delimiter)) {
        parts.push_back(part);
    }
    // 保留空文本和末尾空字段
    // 避免文件解析出现歧义
    if (text.empty()) {
        parts.push_back("");
    } else if (text.back() == delimiter) {
        parts.push_back("");
    }
    return parts;
}

string TimeSlotToText(core::TimeSlot slot) {
    switch (slot) {
        case core::TimeSlot::kMorning: return "上午";
        case core::TimeSlot::kAfternoon: return "下午";
    }
    return "未知";
}

optional<core::TimeSlot> ParseTimeSlotToken(const string& token) {
    if (token == "上午" || token == "MORNING") return core::TimeSlot::kMorning;
    if (token == "下午" || token == "AFTERNOON") return core::TimeSlot::kAfternoon;
    return nullopt;
}

optional<int> ParseIntToken(const string& token) {
    try {
        size_t consumed = 0;
        const int value = stoi(token, &consumed);
        if (consumed != token.size()) {
            return nullopt;
        }
        return value;
    } catch (...) {
        return nullopt;
    }
}

optional<bool> ParseBoolToken(const string& token) {
    if (token == "1" || token == "true" || token == "TRUE") return true;
    if (token == "0" || token == "false" || token == "FALSE") return false;
    return nullopt;
}

string BoolToToken(bool value) {
    return value ? "1" : "0";
}

string RegistrationStatusToText(core::RegistrationStatus status) {
    switch (status) {
        case core::RegistrationStatus::kQueued: return "排队中";
        case core::RegistrationStatus::kInConsultation: return "就诊中";
        case core::RegistrationStatus::kCompleted: return "已完成";
        case core::RegistrationStatus::kCancelled: return "已取消";
        case core::RegistrationStatus::kStopped: return "已停诊";
        case core::RegistrationStatus::kVoided: return "已作废";
        case core::RegistrationStatus::kDeleted: return "已删除";
    }
    return "未知";
}

optional<core::RegistrationStatus> ParseRegistrationStatusToken(const string& token) {
    if (token == "排队中" || token == "QUEUED") return core::RegistrationStatus::kQueued;
    if (token == "就诊中" || token == "IN_CONSULTATION") return core::RegistrationStatus::kInConsultation;
    if (token == "已完成" || token == "COMPLETED") return core::RegistrationStatus::kCompleted;
    if (token == "已取消" || token == "CANCELLED") return core::RegistrationStatus::kCancelled;
    if (token == "已停诊" || token == "STOPPED") return core::RegistrationStatus::kStopped;
    if (token == "已作废" || token == "VOIDED") return core::RegistrationStatus::kVoided;
    if (token == "已删除" || token == "DELETED") return core::RegistrationStatus::kDeleted;
    return nullopt;
}

string PrescriptionStatusToText(core::PrescriptionStatus status) {
    switch (status) {
        case core::PrescriptionStatus::kPendingDispense: return "待发药";
        case core::PrescriptionStatus::kDispensed: return "已发药";
        case core::PrescriptionStatus::kReturned: return "已退药";
        case core::PrescriptionStatus::kRolledBack: return "已回滚";
    }
    return "未知";
}

optional<core::PrescriptionStatus> ParsePrescriptionStatusToken(const string& token) {
    if (token == "待发药" || token == "PENDING" || token == "PENDING_DISPENSE") return core::PrescriptionStatus::kPendingDispense;
    if (token == "已发药" || token == "DISPENSED") return core::PrescriptionStatus::kDispensed;
    if (token == "已退药" || token == "RETURNED") return core::PrescriptionStatus::kReturned;
    if (token == "已回滚" || token == "ROLLED_BACK") return core::PrescriptionStatus::kRolledBack;
    return nullopt;
}

string InpatientStatusToText(core::InpatientStatus status) {
    switch (status) {
        case core::InpatientStatus::kAdmitted: return "在院";
        case core::InpatientStatus::kPendingDischarge: return "待出院结算";
        case core::InpatientStatus::kDischarged: return "已出院";
        case core::InpatientStatus::kVoided: return "已作废";
        case core::InpatientStatus::kDeleted: return "已删除";
    }
    return "未知";
}

optional<core::InpatientStatus> ParseInpatientStatusToken(const string& token) {
    if (token == "在院" || token == "ADMITTED") return core::InpatientStatus::kAdmitted;
    if (token == "待出院结算" || token == "PENDING_DISCHARGE") return core::InpatientStatus::kPendingDischarge;
    if (token == "已出院" || token == "DISCHARGED") return core::InpatientStatus::kDischarged;
    if (token == "已作废" || token == "VOIDED") return core::InpatientStatus::kVoided;
    if (token == "已删除" || token == "DELETED") return core::InpatientStatus::kDeleted;
    return nullopt;
}

string WardTypeToText(core::WardType type) {
    switch (type) {
        case core::WardType::kGeneral: return "普通";
        case core::WardType::kSingle: return "单人";
        case core::WardType::kIcu: return "重症监护";
    }
    return "未知";
}

optional<core::WardType> ParseWardTypeToken(const string& token) {
    if (token == "普通" || token == "GENERAL") return core::WardType::kGeneral;
    if (token == "单人" || token == "SINGLE") return core::WardType::kSingle;
    if (token == "重症监护" || token == "ICU") return core::WardType::kIcu;
    return nullopt;
}

string BedStatusToText(core::BedStatus status) {
    switch (status) {
        case core::BedStatus::kAvailable: return "空闲";
        case core::BedStatus::kOccupied: return "占用";
        case core::BedStatus::kMaintenance: return "维护中";
        case core::BedStatus::kCleaning: return "清洁中";
    }
    return "未知";
}

optional<core::BedStatus> ParseBedStatusToken(const string& token) {
    if (token == "空闲" || token == "AVAILABLE") return core::BedStatus::kAvailable;
    if (token == "占用" || token == "OCCUPIED") return core::BedStatus::kOccupied;
    if (token == "维护中" || token == "MAINTENANCE") return core::BedStatus::kMaintenance;
    if (token == "清洁中" || token == "CLEANING") return core::BedStatus::kCleaning;
    return nullopt;
}

}  // namespace hospital::app::runtime

