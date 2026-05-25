#include "app/runtime/console_app.h"

#include <iostream>
#include <istream>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

#include "app/runtime/console_features.h"
#include "app/runtime/console_io.h"
#include "app/runtime/console_menu_helpers.h"
#include "app/runtime/console_patient.h"
#include "app/runtime/runtime_codec.h"
#include "app/runtime/runtime_state.h"
#include "core/types.h"
#include "domain/entities.h"
#include "modules/auth/auth_service.h"

using namespace std;
using namespace hospital;

namespace {

using hospital::app::runtime::ApplyAccountPasswordFile;
using hospital::app::runtime::BuildSeedAccounts;
using hospital::app::runtime::ConfigureConsoleUtf8IfNeeded;
using hospital::app::runtime::EnsurePatientAccounts;
using hospital::app::runtime::ReadMenuChoice;
using hospital::app::runtime::ReadRequiredText;
using hospital::app::runtime::RunPatientPortalEntry;
using hospital::app::runtime::RunPatientViewMenu;
using hospital::app::runtime::RuntimeState;
using hospital::app::runtime::SaveAccountPasswords;

struct RuntimeRiskSummary {
    size_t low_stock = 0;
    size_t pending_dispense = 0;
    size_t pending_inpatient_settlement = 0;
};

RuntimeRiskSummary BuildRuntimeRiskSummary(const RuntimeState& s) {
    // 首页只显示关键风险摘要
    // 避免头部信息过多
    RuntimeRiskSummary summary;
    summary.low_stock = s.inventory_service.TopLowStock(s.drugs, s.drugs.size()).size();
    for (const auto& prescription : s.prescriptions) {
        if (prescription.active && prescription.status == core::PrescriptionStatus::kPendingDispense) {
            ++summary.pending_dispense;
        }
    }
    for (const auto& inpatient : s.inpatients) {
        if (!inpatient.active || inpatient.status == core::InpatientStatus::kDischarged) {
            continue;
        }
        if (s.inpatient_service.BuildSummary(inpatient.id, s.wards, s.inpatients).pending_amount > 0) {
            ++summary.pending_inpatient_settlement;
        }
    }
    return summary;
}

string DisplayMenuLabel(const string& label) {
    if (label == "login") return "登录";
    if (label == "exit") return "退出系统";
    if (label == "logout") return "退出登录";
    if (label == "registration") return "门诊挂号管理";
    if (label == "inpatient") return "住院与床位管理";
    if (label == "inventory-bed") return "药房库存与发药管理";
    if (label == "reports") return "报表查询中心";
    if (label == "data-io") return "数据导入、保存与读取";
    if (label == "doctor-management") return "医生管理";
    if (label == "department-clinic") return "看诊、检查与处方管理";
    if (label == "prescription-dispense") return "药房库存与发药管理";
    if (label == "department-reports") return "报表查询中心";
    if (label == "my-registrations") return "查看我的挂号记录";
    if (label == "my-consultations") return "查看我的看诊记录";
    if (label == "my-fees") return "查看我的费用清单";
    if (label == "my-inpatient") return "查看我的住院记录";
    if (label == "my-timeline") return "查看我的就医时间线";
    if (label == "change-password") return "修改密码";
    if (label == "back") return "返回";
    return label;
}
void PrintMainHeader(ostream& out,
                     const RuntimeState& s,
                     const optional<domain::Account>& account,
                     const string& current_date,
                     core::TimeSlot current_slot) {
    out << "\n========== 医院信息管理控制台 ==========\n";
    out << "时间来源：系统时钟\n";
    out << "当前日期：" << current_date << "\n";
    out << "当前时段：" << hospital::app::runtime::TimeSlotToText(current_slot) << "\n";
    out << "当前账号：" << (account.has_value() ? account->name : "未登录") << "\n";
    if (account.has_value() && account->role == core::Role::kAdmin) {
        const auto risk = BuildRuntimeRiskSummary(s);
        out << "风险摘要：低库存=" << risk.low_stock
            << " 待发药=" << risk.pending_dispense
            << " 待结算住院记录=" << risk.pending_inpatient_settlement << "\n";
        out << "种子数据加载摘要：患者=" << s.last_seed_summary.loaded_patients
            << " 医生=" << s.last_seed_summary.loaded_doctors
            << " 科室=" << s.last_seed_summary.loaded_departments
            << " 药品=" << s.last_seed_summary.loaded_drugs
            << " 病区=" << s.last_seed_summary.loaded_wards
            << " 床位=" << s.last_seed_summary.loaded_beds << "\n";
        if (!s.last_seed_error.empty()) {
            out << "种子数据错误：" << s.last_seed_error << "\n";
        }
    }
    out << "=================================\n";
}

string ResolveMenuLabel(const vector<pair<int, string>>& menu, int choice) {
    for (const auto& item : menu) {
        if (item.first == choice) {
            return item.second;
        }
    }
    return "";
}

void AppendAuditWarning(ostream& out, const core::OperationResult& result) {
    if (!result.Ok()) {
        out << "警告：写入审计日志失败：" << hospital::app::runtime::LocalizeConsoleMessage(result.message) << "\n";
    }
}

bool HandleChangePassword(RuntimeState& state,
                          modules::auth::AuthService& auth_service,
                          istream& in,
                          ostream& out) {
    const optional<domain::Account> current = auth_service.CurrentAccount();
    if (!current.has_value()) {
        out << "尚未登录，无法修改密码。\n";
        return true;
    }

    const string current_password = ReadRequiredText(in, out, "请输入当前密码：");
    if (current_password.empty()) return false;
    const string new_password = ReadRequiredText(in, out, "请输入新密码：");
    if (new_password.empty()) return false;
    const string confirm_password = ReadRequiredText(in, out, "请再次输入新密码：");
    if (confirm_password.empty()) return false;
    if (new_password != confirm_password) {
        const core::OperationResult mismatch{core::ErrorCode::kInvalidInput, "两次输入的新密码不一致"};
        AppendAuditWarning(out, state.AppendAuditLog(&current.value(), "CHANGE_PASSWORD", "ACCOUNT", current->id, mismatch));
        out << "修改失败：" << mismatch.message << "\n";
        return true;
    }

    const auto result = auth_service.ChangeCurrentPassword(current_password, new_password);
    if (!result.Ok()) {
        AppendAuditWarning(out, state.AppendAuditLog(&current.value(), "CHANGE_PASSWORD", "ACCOUNT", current->id, result));
        out << "修改失败：" << result.message << "\n";
        return true;
    }
    const vector<domain::Account>* accounts = auth_service.Accounts();
    if (accounts == nullptr || !SaveAccountPasswords(*accounts)) {
        const core::OperationResult persist_failure{core::ErrorCode::kPersistenceFailure, "密码文件保存失败"};
        AppendAuditWarning(out,
                           state.AppendAuditLog(&current.value(),
                                                "CHANGE_PASSWORD",
                                                "ACCOUNT",
                                                current->id,
                                                persist_failure));
        out << "修改失败：" << persist_failure.message << "\n";
        return true;
    }

    AppendAuditWarning(out, state.AppendAuditLog(&current.value(), "CHANGE_PASSWORD", "ACCOUNT", current->id, result));
    out << "密码修改成功。\n";
    return true;
}

}  // 匿名命名空间

namespace hospital::app::runtime {

int RunConsoleApp(istream& in, ostream& out) {
    ConfigureConsoleUtf8IfNeeded(in, out);

    vector<domain::Account> accounts = BuildSeedAccounts();
    const bool persistence_enabled = (&in == &cin);
    RuntimeState state(persistence_enabled);
    EnsurePatientAccounts(&accounts, state.patients);
    EnsureDoctorAccounts(&accounts, state.doctors);
    ApplyAccountPasswordFile(&accounts);
    modules::auth::AuthService auth_service(&accounts);

    // 控制台入口使用两层循环
    // 分别处理未登录入口和已登录主菜单
    while (true) {
        const string current_date = state.clock.Today();
        const core::TimeSlot current_slot = state.clock.CurrentSlot();
        const optional<domain::Account> current = auth_service.CurrentAccount();
        PrintMainHeader(out, state, current, current_date, current_slot);
        if (!current.has_value()) {
            out << "1. 登录\n2. 患者门户\n0. 退出\n";
            const auto choice = ReadMenuChoice(in, out, {0, 1, 2}, "请选择入口：");
            if (!choice.has_value() || choice.value() == 0) {
                out << "系统已退出。\n";
                return 0;
            }
            if (choice.value() == 1) {
                const string account_id = ReadRequiredText(in, out, "请输入账号：");
                if (account_id.empty()) return 0;
                const string password = ReadRequiredText(in, out, "请输入密码：");
                if (password.empty()) return 0;
                const auto login = auth_service.Login(account_id, password);
                if (!login.Ok()) {
                    domain::Account login_attempt;
                    login_attempt.id = account_id;
                    login_attempt.name = account_id;
                    login_attempt.role = core::Role::kPatient;
                    AppendAuditWarning(out, state.AppendAuditLog(&login_attempt, "LOGIN", "ACCOUNT", account_id, login));
                    out << "登录失败：" << login.message << "\n";
                    continue;
                }
                const optional<domain::Account> current_after_login = auth_service.CurrentAccount();
                AppendAuditWarning(out,
                                   state.AppendAuditLog(current_after_login.has_value() ? &current_after_login.value() : nullptr,
                                                        "LOGIN",
                                                        "ACCOUNT",
                                                        account_id,
                                                        login));
                out << "登录成功。\n";
                continue;
            }
            if (!RunPatientPortalEntry(state, auth_service, in, out)) return 0;
            continue;
        }

        const auto menu = auth_service.BuildMainMenu();
        vector<int> allowed;
        out << "[主菜单]\n";
        for (const auto& item : menu) {
            allowed.push_back(item.first);
            out << item.first << ". " << DisplayMenuLabel(item.second) << "\n";
        }
        const auto choice = ReadMenuChoice(in, out, allowed, "请选择菜单：");
        if (!choice.has_value()) return 0;
        if (choice.value() == 0) {
            const optional<domain::Account> before_logout = auth_service.CurrentAccount();
            AppendAuditWarning(out,
                               state.AppendAuditLog(before_logout.has_value() ? &before_logout.value() : nullptr,
                                                    "LOGOUT",
                                                    "ACCOUNT",
                                                    before_logout.has_value() ? before_logout->id : "",
                                                    true,
                                                    "logout"));
            auth_service.Logout();
            out << "已退出登录。\n";
            continue;
        }

        const string label = ResolveMenuLabel(menu, choice.value());
        bool ok = true;
        if (label == "registration") ok = RunRegistrationMenu(state, in, out, current.value(), current_date);
        else if (label == "department-clinic") ok = RunConsultationMenu(state, in, out, current.value(), current_date);
        else if (label == "inventory-bed" || label == "prescription-dispense") ok = RunInventoryMenu(state, in, out, current.value());
        else if (label == "inpatient") ok = RunInpatientMenu(state, in, out, current.value());
        else if (label == "reports" || label == "department-reports") ok = RunReportsMenu(state, in, out, current.value());
        else if (label == "data-io") ok = RunDataIoMenu(state, in, out, current.value());
        else if (label == "doctor-management") ok = RunDoctorManagementMenu(state, &accounts, in, out, current.value());
        else if (label == "change-password") ok = HandleChangePassword(state, auth_service, in, out);
        else if (label == "my-registrations" || label == "my-consultations" || label == "my-fees" ||
                 label == "my-inpatient" || label == "my-timeline") {
            ok = RunPatientViewMenu(state, in, out, current.value(), label);
        } else {
            out << "已进入菜单：" << DisplayMenuLabel(label) << "\n";
        }
        if (!ok) return 0;
    }
}

}  // namespace hospital::app::runtime
