/*******************************************************
 Haoke Community Edition Extension - Feature 3
 Quick Templates & Offline Smart Natural-Language / SMS Parser
 GNU GPL v2.0
 ********************************************************/

#include "HaokeQuickParser.h"
#include "HaokeCommon.h"

#include "model/AccountModel.h"
#include "model/CategoryModel.h"
#include "model/InfoModel.h"

#include <wx/regex.h>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cmath>

namespace haoke
{

namespace
{

std::vector<QuickTemplate> defaultTemplates()
{
    const int64 defAcct = findDefaultAccountId();
    auto mk = [defAcct](const char* id, const char* nameZh, const char* nameEn,
                        const char* type, double amt, const char* catZh, const char* catEn,
                        const char* payeeZh, const char* payeeEn) {
        QuickTemplate t;
        t.id = wxString::FromUTF8(id);
        t.name = tr(nameZh, nameEn);
        t.trxType = wxString::FromUTF8(type);
        t.amount = amt;
        t.accountId = defAcct;
        t.categoryId = findCategoryByName(tr(catZh, catEn));
        t.payeeName = tr(payeeZh, payeeEn);
        return t;
    };

    return {
        mk("tpl_breakfast", "早餐", "Breakfast", "Withdrawal", 12.0, "餐饮", "Food", "早餐店", "Breakfast"),
        mk("tpl_lunch",     "工作餐", "Lunch", "Withdrawal", 28.0, "餐饮", "Food", "快餐店", "Lunch"),
        mk("tpl_coffee",    "咖啡奶茶", "Coffee", "Withdrawal", 18.0, "餐饮", "Food", "咖啡馆", "Coffee Shop"),
        mk("tpl_commute",   "地铁公交", "Commute", "Withdrawal", 5.0, "交通出行", "Automobile", "公共交通", "Transit"),
        mk("tpl_salary",    "月度工资", "Salary", "Deposit", 10000.0, "工资收入", "Income", "公司发薪", "Employer")
    };
}

bool containsAny(const wxString& hayLower, const std::vector<const char*>& needles)
{
    for (const char* n : needles) {
        if (hayLower.Contains(wxString::FromUTF8(n).Lower())) {
            return true;
        }
    }
    return false;
}

} // namespace

std::vector<QuickTemplate> HaokeQuickParser::loadTemplates()
{
    const wxString raw = InfoModel::instance().getString(KEY_QUICK_TEMPLATES, wxEmptyString);
    if (raw.empty()) {
        return defaultTemplates();
    }

    rapidjson::Document doc;
    doc.Parse(raw.utf8_str().data());
    if (doc.HasParseError() || !doc.IsArray()) {
        return defaultTemplates();
    }

    std::vector<QuickTemplate> list;
    for (auto it = doc.Begin(); it != doc.End(); ++it) {
        if (!it->IsObject()) continue;
        QuickTemplate t;
        if (it->HasMember("id") && (*it)["id"].IsString())
            t.id = wxString::FromUTF8((*it)["id"].GetString());
        if (it->HasMember("name") && (*it)["name"].IsString())
            t.name = wxString::FromUTF8((*it)["name"].GetString());
        if (it->HasMember("trxType") && (*it)["trxType"].IsString())
            t.trxType = wxString::FromUTF8((*it)["trxType"].GetString());
        if (it->HasMember("amount") && (*it)["amount"].IsNumber())
            t.amount = (*it)["amount"].GetDouble();
        if (it->HasMember("accountId") && (*it)["accountId"].IsInt64())
            t.accountId = (*it)["accountId"].GetInt64();
        if (it->HasMember("toAccountId") && (*it)["toAccountId"].IsInt64())
            t.toAccountId = (*it)["toAccountId"].GetInt64();
        if (it->HasMember("categoryId") && (*it)["categoryId"].IsInt64())
            t.categoryId = (*it)["categoryId"].GetInt64();
        if (it->HasMember("payeeName") && (*it)["payeeName"].IsString())
            t.payeeName = wxString::FromUTF8((*it)["payeeName"].GetString());
        if (it->HasMember("notes") && (*it)["notes"].IsString())
            t.notes = wxString::FromUTF8((*it)["notes"].GetString());
        if (!t.name.empty()) {
            list.push_back(std::move(t));
        }
    }
    return list.empty() ? defaultTemplates() : list;
}

bool HaokeQuickParser::saveTemplates(const std::vector<QuickTemplate>& templates)
{
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartArray();
    for (const auto& t : templates) {
        w.StartObject();
        w.Key("id");          w.String(t.id.utf8_str().data());
        w.Key("name");        w.String(t.name.utf8_str().data());
        w.Key("trxType");     w.String(t.trxType.utf8_str().data());
        w.Key("amount");      w.Double(t.amount);
        w.Key("accountId");   w.Int64(t.accountId.GetValue());
        w.Key("toAccountId"); w.Int64(t.toAccountId.GetValue());
        w.Key("categoryId");  w.Int64(t.categoryId.GetValue());
        w.Key("payeeName");   w.String(t.payeeName.utf8_str().data());
        w.Key("notes");       w.String(t.notes.utf8_str().data());
        w.EndObject();
    }
    w.EndArray();
    InfoModel::instance().saveString(KEY_QUICK_TEMPLATES, wxString::FromUTF8(sb.GetString()));
    return true;
}

QuickParsedEntry HaokeQuickParser::parseText(const wxString& rawInput)
{
    QuickParsedEntry out;
    wxString text = rawInput;
    text.Trim(true).Trim(false);
    if (text.empty()) return out;

    out.notes = text;
    wxString cleaned = text;
    const wxString lower = text.Lower();

    // 1. Detect transaction type
    if (containsAny(lower, {
            "收入", "收款", "到账", "工资", "发薪", "报销到账", "退款", "返现", "转入", "进账",
            "deposit", "income", "salary", "refund", "received"
        })) {
        out.trxType = TrxType(TrxType::e_deposit);
    }
    else if (containsAny(lower, {"转账", "还款", "划转", "transfer", "repay"})) {
        out.trxType = TrxType(TrxType::e_transfer);
    }
    else {
        out.trxType = TrxType(TrxType::e_withdrawal);
    }

    // 2. Detect date
    wxDateTime dt = wxDateTime::Today();
    wxRegEx reIso("([12][0-9]{3})[-/.]([0-9]{1,2})[-/.]([0-9]{1,2})");
    wxRegEx reCnMd(wxString::FromUTF8("([0-9]{1,2})月([0-9]{1,2})[日号]"));
    if (reIso.Matches(cleaned)) {
        long y = 0, m = 0, d = 0;
        reIso.GetMatch(cleaned, 1).ToLong(&y);
        reIso.GetMatch(cleaned, 2).ToLong(&m);
        reIso.GetMatch(cleaned, 3).ToLong(&d);
        if (y >= 1970 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
            out.isoDate = wxString::Format("%04ld-%02ld-%02ld", y, m, d);
        }
        reIso.ReplaceFirst(&cleaned, " ");
    }
    else if (reCnMd.Matches(cleaned)) {
        long m = 0, d = 0;
        reCnMd.GetMatch(cleaned, 1).ToLong(&m);
        reCnMd.GetMatch(cleaned, 2).ToLong(&d);
        if (m >= 1 && m <= 12 && d >= 1 && d <= 31) {
            out.isoDate = wxString::Format("%04d-%02ld-%02ld", dt.GetYear(), m, d);
        }
        reCnMd.ReplaceFirst(&cleaned, " ");
    }
    else if (lower.Contains(wxString::FromUTF8("前天"))) {
        dt.Subtract(wxDateSpan::Days(2));
        out.isoDate = dt.FormatISODate();
        cleaned.Replace(wxString::FromUTF8("前天"), " ");
    }
    else if (lower.Contains(wxString::FromUTF8("昨天")) || lower.Contains("yesterday")) {
        dt.Subtract(wxDateSpan::Days(1));
        out.isoDate = dt.FormatISODate();
        cleaned.Replace(wxString::FromUTF8("昨天"), " ");
        cleaned.Replace("yesterday", " ");
    }
    else {
        out.isoDate = dt.FormatISODate();
        cleaned.Replace(wxString::FromUTF8("今天"), " ");
        cleaned.Replace("today", " ");
    }

    // 3. Mask out bank card last-4 digits and time expressions before extracting amount
    wxString amtSearch = cleaned;
    wxRegEx reCardTail(wxString::FromUTF8("(尾号|卡号|账户|card)\\s*[0-9]{3,6}"), wxRE_ICASE);
    reCardTail.ReplaceAll(&amtSearch, " ");
    wxRegEx reClock("[0-9]{1,2}:[0-9]{2}(:[0-9]{2})?");
    reClock.ReplaceAll(&amtSearch, " ");

    // Prefer explicit currency/amount patterns first
    double foundAmount = 0.0;
    auto tryExtract = [&](const wxString& pattern, size_t groupIdx) -> bool {
        wxRegEx re(pattern, wxRE_ICASE);
        if (re.Matches(amtSearch)) {
            wxString numStr = re.GetMatch(amtSearch, groupIdx);
            numStr.Replace(",", "");
            double val = 0.0;
            if (numStr.ToDouble(&val) && val > 0.0) {
                foundAmount = std::round(val * 100.0) / 100.0;
                return true;
            }
        }
        return false;
    };

    if (!tryExtract(wxString::FromUTF8("(?:人民币|RMB|CNY|USD|¥|￥|\\$)\\s*([0-9]+(?:,[0-9]{3})*(?:\\.[0-9]{1,2})?)"), 1)) {
        if (!tryExtract(wxString::FromUTF8("(?:支出|消费|扣款|付款|收入|收款|到账|转账|还款|金额)[:：]?\\s*([0-9]+(?:,[0-9]{3})*(?:\\.[0-9]{1,2})?)"), 1)) {
            if (!tryExtract(wxString::FromUTF8("([0-9]+(?:,[0-9]{3})*(?:\\.[0-9]{1,2})?)\\s*(?:元|块|RMB|CNY|USD)"), 1)) {
                tryExtract("([0-9]+(?:\\.[0-9]{1,2})?)", 1);
            }
        }
    }
    out.amount = foundAmount;
    out.valid = (out.amount > 0.0);

    // 4. Match known account name from database
    const auto accounts = AccountModel::instance().find_data_a();
    for (const auto& a : accounts) {
        if (!a.is_open() || a.m_name.length() < 2) continue;
        if (lower.Contains(a.m_name.Lower())) {
            out.accountId = a.m_id;
            out.accountHint = a.m_name;
            break;
        }
    }
    if (out.accountId <= 0) {
        if (lower.Contains(wxString::FromUTF8("微信"))) out.accountHint = wxString::FromUTF8("微信");
        else if (lower.Contains(wxString::FromUTF8("支付宝"))) out.accountHint = wxString::FromUTF8("支付宝");
        else if (lower.Contains(wxString::FromUTF8("信用卡"))) out.accountHint = wxString::FromUTF8("信用卡");
        out.accountId = findAccountByHint(out.accountHint);
    }

    // 5. Extract merchant/payee from structured SMS or residual tokens
    wxRegEx reMerchant(wxString::FromUTF8("(?:商户|对方|收款方|付款方|在)[:：]?\\s*([^，,。；;\\s]{2,24})"));
    if (reMerchant.Matches(text)) {
        out.payeeName = reMerchant.GetMatch(text, 1);
    }
    else {
        wxString residual = amtSearch;
        wxRegEx reNums("[0-9]+(?:,[0-9]{3})*(?:\\.[0-9]{1,2})?");
        reNums.ReplaceAll(&residual, " ");
        for (const char* stop : {
            "人民币", "RMB", "CNY", "USD", "¥", "￥", "$", "元", "块",
            "微信支付", "支付宝", "支出", "消费", "付款", "收入", "收款", "到账", "转账", "还款",
            "spent", "paid", "on", "at", "for", "from", "to"
        }) {
            residual.Replace(wxString::FromUTF8(stop), " ");
        }
        if (!out.accountHint.empty()) {
            residual.Replace(out.accountHint, " ");
        }
        wxStringTokenizer tk(residual, " \t\r\n，,。；;:：[]【】()");
        wxString picked;
        while (tk.HasMoreTokens()) {
            wxString tok = tk.GetNextToken();
            tok.Trim(true).Trim(false);
            if (tok.length() >= 1) {
                picked = tok;
                break;
            }
        }
        out.payeeName = picked.empty() ? tr("快捷记账", "Quick Entry") : picked;
    }

    // 6. Match category using shared import rules
    const auto rules = loadImportRules();
    const ImportRule* matched = matchImportRule(rules, text, out.trxType.key());
    if (matched) {
        out.categoryName = matched->categoryName;
        out.categoryId = findCategoryByName(matched->categoryName);
        if (!matched->payeeOverride.empty()) {
            out.payeeName = matched->payeeOverride;
        }
        if (out.accountId <= 0 && !matched->accountHint.empty()) {
            out.accountId = findAccountByHint(matched->accountHint);
        }
    }

    return out;
}

} // namespace haoke
