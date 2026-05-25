#include "modules/auth/auth_service.h"

#include "modules/auth/password_hash.h"

using namespace std;

namespace hospital::modules::auth {
namespace {

constexpr const char* kLoginFailedMessage = "账号或密码错误";

}  // 匿名命名空间

AuthService::AuthService(vector<domain::Account>* accounts) : accounts_(accounts) {}

core::OperationResult AuthService::Login(const string& account_id, const string& password) {
    if (accounts_ == nullptr) {
        return {core::ErrorCode::kInvalidInput, "账号存储未初始化"};
    }
    if (account_id.empty() || password.empty()) {
        return {core::ErrorCode::kPermissionDenied, kLoginFailedMessage};
    }
    const string password_md5 = Md5Hex(password);
    // 登录失败统一返回同一条消息
    // 避免泄露账号是否存在
    for (const domain::Account& account : *accounts_) {
        if (account.id == account_id && IsMd5Hex(account.password_md5) && account.password_md5 == password_md5) {
            current_ = account;
            return {core::ErrorCode::kOk, "登录成功"};
        }
    }
    return {core::ErrorCode::kPermissionDenied, kLoginFailedMessage};
}

core::OperationResult AuthService::EnterPatientPortal() const {
    if (!current_.has_value()) {
        return {core::ErrorCode::kPermissionDenied, "尚未登录"};
    }
    if (current_->role != core::Role::kPatient) {
        return {core::ErrorCode::kPermissionDenied, "只有患者账号可以进入患者门户"};
    }
    return {core::ErrorCode::kOk, "患者门户访问成功"};
}

core::OperationResult AuthService::RegisterPatientAccount(const string& patient_id,
                                                          const string& patient_name,
                                                          const string& initial_password) {
    if (accounts_ == nullptr) {
        return {core::ErrorCode::kInvalidInput, "账号存储未初始化"};
    }
    if (patient_id.empty() || patient_name.empty() || initial_password.empty()) {
        return {core::ErrorCode::kInvalidInput, "患者账号信息不完整"};
    }
    if (HasAccount(patient_id)) {
        return {core::ErrorCode::kAlreadyExists, "账号已存在"};
    }
    accounts_->push_back({patient_id, patient_name, core::Role::kPatient, "SELF", Md5Hex(initial_password)});
    return {core::ErrorCode::kOk, patient_id};
}

core::OperationResult AuthService::ChangeCurrentPassword(const string& current_password,
                                                         const string& new_password) {
    if (accounts_ == nullptr) {
        return {core::ErrorCode::kInvalidInput, "账号存储未初始化"};
    }
    if (!current_.has_value()) {
        return {core::ErrorCode::kPermissionDenied, "尚未登录"};
    }
    if (current_password.empty() || new_password.empty()) {
        return {core::ErrorCode::kInvalidInput, "密码不能为空"};
    }
    if (current_password == new_password) {
        return {core::ErrorCode::kInvalidInput, "新密码不能与旧密码相同"};
    }

    const string current_password_md5 = Md5Hex(current_password);
    const string new_password_md5 = Md5Hex(new_password);
    for (domain::Account& account : *accounts_) {
        if (account.id != current_->id) {
            continue;
        }
        if (!IsMd5Hex(account.password_md5) || account.password_md5 != current_password_md5) {
            return {core::ErrorCode::kPermissionDenied, "当前密码错误"};
        }
        account.password_md5 = new_password_md5;
        current_ = account;
        return {core::ErrorCode::kOk, "密码修改成功"};
    }
    return {core::ErrorCode::kNotFound, "未找到当前账号"};
}

bool AuthService::HasAccount(const string& account_id) const {
    if (accounts_ == nullptr) {
        return false;
    }
    for (const domain::Account& account : *accounts_) {
        if (account.id == account_id) {
            return true;
        }
    }
    return false;
}

void AuthService::Logout() {
    current_.reset();
}

vector<pair<int, string>> AuthService::BuildMainMenu() const {
    if (!current_.has_value()) {
        return {{1, "login"}, {0, "exit"}};
    }
    // 主菜单由角色决定
    // 控制台层只负责渲染菜单
    if (current_->role == core::Role::kAdmin) {
        return {{1, "registration"},
                {2, "department-clinic"},
                {3, "inventory-bed"},
                {4, "inpatient"},
                {5, "reports"},
                {6, "data-io"},
                {7, "doctor-management"},
                {8, "change-password"},
                {0, "logout"}};
    }
    if (current_->role == core::Role::kDoctor) {
        return {{1, "department-clinic"}, {2, "prescription-dispense"}, {3, "inpatient"},
                {4, "department-reports"}, {5, "change-password"}, {0, "logout"}};
    }
    return {{1, "my-registrations"},
            {2, "my-consultations"},
            {3, "my-fees"},
            {4, "my-inpatient"},
            {5, "my-timeline"},
            {6, "change-password"},
            {0, "back"}};
}

const vector<domain::Account>* AuthService::Accounts() const {
    return accounts_;
}

optional<domain::Account> AuthService::CurrentAccount() const {
    return current_;
}

}  // namespace hospital::modules::auth
