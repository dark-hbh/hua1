#include "app/runtime/console_menu_helpers.h"

#include <istream>
#include <ostream>

#include "app/runtime/console_io.h"
#include "app/runtime/runtime_codec.h"
#include "core/time_utils.h"
#include "modules/consultation/consultation_service.h"

namespace hospital::app::runtime {

using namespace std;

namespace {

string CandidateGenericName(const modules::consultation::DrugSearchResult& candidate) {
    return candidate.generic_name.empty() ? candidate.trade_name : candidate.generic_name;
}

optional<string> SelectDrugCandidateFromKeyword(const string& keyword,
                                                const core::LinkedList<domain::Drug>& drugs,
                                                istream& in,
                                                ostream& out) {
    const auto candidates = modules::consultation::ConsultationService(nullptr).SearchDrugCandidates(keyword, drugs, 10);
    if (candidates.empty()) {
        out << "未找到匹配药品。\n";
        return nullopt;
    }

    out << "候选药品如下：\n";
    vector<int> allowed;
    for (size_t idx = 0; idx < candidates.size(); ++idx) {
        const int menu_no = static_cast<int>(idx + 1);
        allowed.push_back(menu_no);
        out << menu_no << ". " << candidates[idx].drug_id << " " << CandidateGenericName(candidates[idx]);
        if (!candidates[idx].trade_name.empty()) {
            out << " | 商品名=" << candidates[idx].trade_name;
        }
        if (!candidates[idx].pinyin.empty()) {
            out << " | 拼音=" << candidates[idx].pinyin;
        }
        out << " | 库存=" << candidates[idx].stock << "\n";
    }

    const auto select = ReadMenuChoice(in, out, allowed, "请选择药品：");
    if (!select.has_value()) {
        return nullopt;
    }
    return candidates[static_cast<size_t>(select.value() - 1)].drug_id;
}

}  // namespace

string LocalizeConsoleMessage(const string& message) {
    if (message == "runtime data loaded") return "运行态数据读取成功";
    if (message == "runtime data saved") return "运行态数据保存成功";
    if (message == "runtime data not found") return "未找到运行态数据";
    if (message == "persistence skipped") return "已跳过持久化";
    if (message == "runtime data save failed") return "运行态数据保存失败";
    if (message == "failed to create audit log directory") return "创建审计日志目录失败";
    if (message == "failed to open audit log file") return "打开审计日志文件失败";
    if (message == "failed to append audit log") return "追加审计日志失败";
    if (message == "bed not found") return "未找到床位";
    if (message == "bed marked as maintenance") return "床位已标记为维护";
    if (message == "bed restored to available") return "床位已恢复可用";
    if (message == "occupied beds cannot be marked as maintenance") return "已占用床位不能标记为维护";
    if (message == "skipped") return "已跳过";
    return message;
}

void PrintResult(ostream& out, const string& action, const core::OperationResult& result) {
    out << action << (result.Ok() ? "成功：" : "失败：") << LocalizeConsoleMessage(result.message) << "\n";
}

optional<int> ReadHourSlotStart(istream& in, ostream& out, const string& prompt) {
    const auto hour = ReadSignedInt(in, out, prompt);
    if (!hour.has_value()) {
        return nullopt;
    }
    if (hour.value() < 0 || hour.value() > 23) {
        out << "无效小时段，请输入 0 到 23 之间的整数。\n";
        return nullopt;
    }
    return hour;
}

int ReadMoneyCents(istream& in, ostream& out, const string& prompt) {
    while (true) {
        const string text = ReadRequiredText(in, out, prompt);
        const auto cents = core::ParseYuanToCents(text);
        if (cents.has_value()) {
            return cents.value();
        }
        out << "金额格式无效，请输入类似 18.50 的数值。\n";
    }
}

optional<string> SelectDrugIdByKeyword(const core::LinkedList<domain::Drug>& drugs,
                                       const string& keyword,
                                       istream& in,
                                       ostream& out) {
    if (keyword.empty()) {
        return nullopt;
    }
    return SelectDrugCandidateFromKeyword(keyword, drugs, in, out);
}

optional<string> SelectDrugIdByKeyword(const core::LinkedList<domain::Drug>& drugs,
                                       istream& in,
                                       ostream& out,
                                       const string& prompt) {
    const string keyword = ReadRequiredText(in, out, prompt);
    return SelectDrugIdByKeyword(drugs, keyword, in, out);
}

optional<vector<domain::PrescriptionItem>> ReadPrescriptionItems(const core::LinkedList<domain::Drug>& drugs,
                                                                 const unordered_map<string, int>& drug_prices,
                                                                 istream& in,
                                                                 ostream& out) {
    const auto count = ReadMenuChoice(in, out, {1, 2, 3}, "请输入处方药品项数：");
    if (!count.has_value()) {
        return nullopt;
    }

    vector<domain::PrescriptionItem> items;
    items.reserve(static_cast<size_t>(count.value()));
    for (int i = 0; i < count.value(); ++i) {
        const auto drug_id = SelectDrugIdByKeyword(drugs, in, out, "请输入药品关键字：");
        if (!drug_id.has_value()) {
            return nullopt;
        }
        const auto quantity = ReadSignedInt(in, out, "请输入数量：");
        if (!quantity.has_value()) {
            return nullopt;
        }

        domain::PrescriptionItem item;
        item.drug_id = drug_id.value();
        item.quantity = quantity.value();

        string drug_name;
        for (const auto& drug : drugs) {
            if (drug.id != item.drug_id) continue;
            if (!drug.generic_name.empty()) {
                drug_name = drug.generic_name;
            } else if (!drug.name.empty()) {
                drug_name = drug.name;
            } else if (!drug.trade_name.empty()) {
                drug_name = drug.trade_name;
            }
            break;
        }
        if (drug_name.empty()) {
            drug_name = item.drug_id;
        }
        item.drug_name_snapshot = drug_name;

        int unit_price = 0;
        const auto price_it = drug_prices.find(item.drug_id);
        if (price_it != drug_prices.end()) {
            unit_price = price_it->second;
        } else {
            unit_price = 500;
        }
        item.unit_price_cents = unit_price;
        item.subtotal_cents = item.quantity * unit_price;
        items.push_back(std::move(item));
    }
    return items;
}

optional<vector<domain::ExamItem>> ReadExamItems(istream& in, ostream& out) {
    const auto count = ReadMenuChoice(in, out, {1, 2, 3, 4, 5}, "请输入检查项目数：");
    if (!count.has_value()) {
        return nullopt;
    }
    vector<domain::ExamItem> items;
    items.reserve(static_cast<size_t>(count.value()));
    for (int i = 0; i < count.value(); ++i) {
        const string name = ReadRequiredText(in, out, "请输入检查项目名称：");
        if (name.empty()) {
            return nullopt;
        }
        items.push_back({name, ReadMoneyCents(in, out, "请输入检查费用（元）：")});
    }
    return items;
}

}  // namespace hospital::app::runtime
