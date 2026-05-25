#include "reports/report_service.h"

#include <sstream>

#include "core/time_utils.h"

using namespace std;

namespace hospital::reports {

namespace {


}  // 匿名命名空间

int ReportService::CalculateRevenue(const RevenueBreakdown& data) const {
    return data.exam_fee + data.dispensed_prescription_fee + data.settled_inpatient_fee;
}

string ReportService::RenderRevenueReport(const RevenueBreakdown& breakdown) const {
    ostringstream oss;
    oss << "检查收入：" << core::FormatCentsAsYuan(breakdown.exam_fee) << "\n"
        << "已发药处方收入：" << core::FormatCentsAsYuan(breakdown.dispensed_prescription_fee) << "\n"
        << "待发药处方金额：" << core::FormatCentsAsYuan(breakdown.pending_prescription_fee) << "\n"
        << "住院结算收入：" << core::FormatCentsAsYuan(breakdown.settled_inpatient_fee) << "\n"
        << "合计收入：" << core::FormatCentsAsYuan(CalculateRevenue(breakdown)) << "\n";
    return oss.str();
}

string ReportService::RenderFeeList(const vector<FeeItem>& fee_items) const {
    ostringstream oss;
    oss << "项目 | 金额 | 状态\n";
    for (const FeeItem& item : fee_items) {
        oss << item.name << " | " << core::FormatCentsAsYuan(item.amount) << " | "
            << (item.count_in_revenue ? "已计入" : "未计入") << "\n";
    }
    return oss.str();
}

string ReportService::RenderInpatientSummary(const InpatientSummary& summary) const {
    ostringstream oss;
    const string patient = summary.patient_name.empty() ? summary.patient_id
                                                        : summary.patient_name + "（" + summary.patient_id + "）";
    oss << "住院号：" << summary.inpatient_id << "\n"
        << "就诊号：" << (summary.consultation_id.empty() ? "-" : summary.consultation_id) << "\n"
        << "患者：" << patient << "\n"
        << "病区：" << (summary.ward_id.empty() ? "-" : summary.ward_id) << "\n"
        << "床位：" << (summary.bed_id.empty() ? "-" : summary.bed_id) << "\n"
        << "病区类型：" << (summary.ward_type.empty() ? "-" : summary.ward_type) << "\n"
        << "已结算金额：" << core::FormatCentsAsYuan(summary.settled_amount) << "\n"
        << "未结算金额：" << core::FormatCentsAsYuan(summary.pending_amount) << "\n"
        << "押金余额：" << core::FormatCentsAsYuan(summary.deposit_balance) << "\n"
        << "每日床位费：" << core::FormatCentsAsYuan(summary.daily_rate_cents) << "\n"
        << "住院费用合计：" << core::FormatCentsAsYuan(summary.stay_cost_cents) << "\n"
        << "住院天数：" << summary.total_days << "\n"
        << "预计出院日期：" << (summary.expected_discharge_date.empty() ? "-" : summary.expected_discharge_date) << "\n"
        << "实际出院时间：" << (summary.actual_discharge_at.empty() ? "-" : summary.actual_discharge_at) << "\n"
        << "上次结算时间：" << (summary.last_settlement_at.empty() ? "-" : summary.last_settlement_at) << "\n"
        << "低余额预警：" << (summary.low_balance_warning ? "是" : "否");
    return oss.str();
}

string ReportService::RenderDoctorWorkload(const vector<DoctorWorkloadRow>& rows) const {
    ostringstream oss;
    oss << "医生 | 科室 | 挂号数 | 就诊数 | 检查项数 | 处方数\n";
    for (const auto& row : rows) {
        const string doctor = row.doctor_name.empty() ? row.doctor_id
                                                       : row.doctor_name + "（" + row.doctor_id + "）";
        oss << doctor << " | " << row.department << " | " << row.registration_count << " | "
            << row.consultation_count << " | " << row.exam_count << " | " << row.prescription_count << "\n";
    }
    return oss.str();
}

string ReportService::RenderDrugInventory(const vector<DrugInventoryRow>& rows) const {
    ostringstream oss;
    oss << "药品编号 | 药品名称 | 已发药数量 | 当前库存 | 低库存阈值\n";
    for (const auto& row : rows) {
        oss << row.drug_id << " | " << row.drug_name << " | " << row.dispensed_quantity << " | "
            << row.stock << " | " << row.low_stock_threshold << "\n";
    }
    return oss.str();
}

string ReportService::RenderBedUtilization(const vector<BedUtilizationRow>& rows) const {
    ostringstream oss;
    oss << "病区 | 科室 | 类型 | 总床位 | 已占用 | 维修/清洁 | 可用 | 使用率\n";
    for (const auto& row : rows) {
        oss << row.ward_id << " | " << row.department << " | " << row.ward_type << " | "
            << row.total_beds << " | " << row.occupied_beds << " | " << row.maintenance_beds << " | "
            << row.available_beds << " | " << row.utilization_percent << "%\n";
    }
    return oss.str();
}

string ReportService::RenderDebtAlerts(const vector<DebtAlertRow>& rows) const {
    ostringstream oss;
    oss << "住院号 | 患者 | 押金余额 | 未结算金额 | 建议补缴 | 上次结算时间\n";
    for (const auto& row : rows) {
        const string patient = row.patient_name.empty() ? row.patient_id
                                                         : row.patient_name + "（" + row.patient_id + "）";
        oss << row.inpatient_id << " | " << patient << " | "
            << core::FormatCentsAsYuan(row.deposit_balance) << " | "
            << core::FormatCentsAsYuan(row.pending_amount) << " | "
            << core::FormatCentsAsYuan(row.suggested_top_up) << " | "
            << row.last_settlement_at << "\n";
    }
    return oss.str();
}

string ReportService::RenderDischargeStatement(const DischargeStatement& statement) const {
    ostringstream oss;
    const string patient = statement.patient_name.empty() ? statement.patient_id
                                                           : statement.patient_name + "（" + statement.patient_id + "）";
    oss << "出院结算单：" << statement.inpatient_id << "\n"
        << "患者：" << patient << "\n"
        << "入院时间：" << statement.admitted_at << "\n"
        << "出院时间：" << statement.discharged_at << "\n"
        << "押金总额：" << core::FormatCentsAsYuan(statement.deposit_paid) << "\n"
        << "已结算金额：" << core::FormatCentsAsYuan(statement.settled_amount) << "\n"
        << "未结算金额：" << core::FormatCentsAsYuan(statement.pending_amount) << "\n"
        << "最终余额：" << core::FormatCentsAsYuan(statement.final_balance) << "\n"
        << "项目 | 金额\n";
    for (const auto& line : statement.lines) {
        string item = line.item;
        if (item == "DEPOSIT_PAID") item = "押金缴纳";
        else if (item == "STAY_DAYS") item = "住院天数";
        else if (item == "WARD_DAILY_RATE") item = "每日床位费";
        else if (item == "WARD_STAY_TOTAL") item = "床位费合计";
        oss << item << " | " << core::FormatCentsAsYuan(line.amount) << "\n";
    }
    return oss.str();
}

}  // namespace hospital::reports
