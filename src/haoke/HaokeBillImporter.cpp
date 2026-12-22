/*******************************************************
 Haoke Community Edition Extension - Feature 1
 WeChat / Alipay / Bank CSV Smart Importer with Dedup & Rules
 GNU GPL v2.0
 ********************************************************/

#include "HaokeBillImporter.h"
#include "HaokeSnapshotManager.h"

#include "model/AccountModel.h"
#include "model/CategoryModel.h"
#include "model/PayeeModel.h"
#include "model/TrxModel.h"

#include <cmath>
#include <set>

namespace haoke
{

namespace
{

wxString cleanCell(const wxString& s)
{
    wxString out = s;
    out.Trim(true).Trim(false);
    // Strip leading tab/apostrophe used by WeChat/Alipay to prevent Excel scientific notation
    while (!out.empty() && (out[0] == '\t' || out[0] == '\'')) {
        out = out.Mid(1);
        out.Trim(false);
    }
    return out;
}

double parseAmountCell(const wxString& s)
{
    wxString cleaned = cleanCell(s);
    cleaned.Replace(wxString::FromUTF8("¥"), "");
    cleaned.Replace(wxString::FromUTF8("￥"), "");
    cleaned.Replace("$", "");
    cleaned.Replace(",", "");
    cleaned.Replace(" ", "");
    cleaned.Replace("+", "");
    double val = 0.0;
    if (!cleaned.ToDouble(&val)) return 0.0;
    return std::round(std::fabs(val) * 100.0) / 100.0;
}

bool parseDateTimeCell(const wxString& cell, wxString& outDate, wxString& outTime)
{
    wxString s = cleanCell(cell);
    s.Replace("/", "-");
    s.Replace(".", "-");
    if (s.length() < 8) return false;

    wxString datePart = s;
    wxString timePart = "12:00:00";
    const int sp = s.Find(' ');
    const int tp = s.Find('T');
    const int splitPos = (sp != wxNOT_FOUND) ? sp : tp;
    if (splitPos != wxNOT_FOUND) {
        datePart = s.Left(static_cast<size_t>(splitPos));
        wxString rest = s.Mid(static_cast<size_t>(splitPos + 1)).Trim(true).Trim(false);
        if (rest.length() >= 8) timePart = rest.Left(8);
        else if (rest.length() == 5) timePart = rest + ":00";
    }

    wxStringTokenizer tk(datePart, "-");
    if (tk.CountTokens() < 3) return false;
    long y = 0, m = 0, d = 0;
    if (!tk.GetNextToken().ToLong(&y)) return false;
    if (!tk.GetNextToken().ToLong(&m)) return false;
    if (!tk.GetNextToken().ToLong(&d)) return false;
    if (y < 1970 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31) return false;

    outDate = wxString::Format("%04ld-%02ld-%02ld", y, m, d);
    outTime = timePart;
    return true;
}

wxString makeFingerprint(const wxString& isoDate, const wxString& typeKey, double amount, const wxString& payee)
{
    const long long cents = static_cast<long long>(std::llround(amount * 100.0));
    return wxString::Format("%s|%s|%lld|%s", isoDate, typeKey, cents, payee.Lower());
}

int findColIndex(const std::vector<wxString>& headers, const std::vector<const char*>& candidates)
{
    for (size_t i = 0; i < headers.size(); ++i) {
        const wxString h = cleanCell(headers[i]).Lower();
        for (const char* c : candidates) {
            const wxString needle = wxString::FromUTF8(c).Lower();
            if (h == needle || h.Contains(needle)) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

} // namespace

wxString HaokeBillImporter::formatDisplayName(BillFormat fmt)
{
    switch (fmt) {
    case BillFormat::WeChat:      return tr("微信支付账单 CSV", "WeChat Pay CSV");
    case BillFormat::Alipay:      return tr("支付宝账单 CSV", "Alipay CSV");
    case BillFormat::GenericBank: return tr("通用银行卡/标准 CSV", "Generic Bank CSV");
    default:                      return tr("未识别格式", "Unknown Format");
    }
}

std::vector<wxString> HaokeBillImporter::parseCsvLine(const wxString& line)
{
    std::vector<wxString> fields;
    wxString cur;
    bool inQuotes = false;
    const size_t n = line.length();

    for (size_t i = 0; i < n; ++i) {
        const wxUniChar ch = line[i];
        if (inQuotes) {
            if (ch == '"') {
                if (i + 1 < n && line[i + 1] == '"') {
                    cur += '"';
                    ++i;
                }
                else {
                    inQuotes = false;
                }
            }
            else {
                cur += ch;
            }
        }
        else {
            if (ch == '"') {
                inQuotes = true;
            }
            else if (ch == ',') {
                fields.push_back(cur);
                cur.clear();
            }
            else if (ch != '\r') {
                cur += ch;
            }
        }
    }
    fields.push_back(cur);
    return fields;
}

BillParseResult HaokeBillImporter::parseFile(
    const wxString& filePath,
    int64 fallbackAccountId,
    const std::vector<ImportRule>& rules)
{
    BillParseResult res;
    wxString content;
    if (!readTextFileAutoEncoding(filePath, content, &res.detectedEncoding)) {
        res.error = tr("无法读取所选账单文件。", "Failed to read the selected bill file.");
        return res;
    }

    // Split lines
    std::vector<wxString> lines;
    {
        wxString cur;
        for (wxUniChar ch : content) {
            if (ch == '\n') {
                lines.push_back(cur);
                cur.clear();
            }
            else if (ch != '\r') {
                cur += ch;
            }
        }
        if (!cur.empty()) lines.push_back(cur);
    }

    // Locate header row and detect format
    int headerIdx = -1;
    std::vector<wxString> headers;
    for (size_t i = 0; i < lines.size() && i < 60; ++i) {
        const wxString& ln = lines[i];
        if (ln.Contains(wxString::FromUTF8("交易时间"))
            && ln.Contains(wxString::FromUTF8("交易对方"))
            && ln.Contains(wxString::FromUTF8("金额")))
        {
            headers = parseCsvLine(ln);
            headerIdx = static_cast<int>(i);
            if (ln.Contains(wxString::FromUTF8("交易分类")) || ln.Contains(wxString::FromUTF8("商品说明"))) {
                res.format = BillFormat::Alipay;
            }
            else if (ln.Contains(wxString::FromUTF8("交易类型")) && ln.Contains(wxString::FromUTF8("商品"))) {
                res.format = BillFormat::WeChat;
            }
            else {
                res.format = BillFormat::GenericBank;
            }
            break;
        }
        // Generic English/Bank CSV header
        const wxString low = ln.Lower();
        if ((low.Contains("date") || low.Contains(wxString::FromUTF8("日期")) || low.Contains(wxString::FromUTF8("时间")))
            && (low.Contains("amount") || low.Contains(wxString::FromUTF8("金额"))
                || low.Contains(wxString::FromUTF8("支出")) || low.Contains(wxString::FromUTF8("收入"))))
        {
            auto cols = parseCsvLine(ln);
            if (cols.size() >= 3) {
                headers = std::move(cols);
                headerIdx = static_cast<int>(i);
                res.format = BillFormat::GenericBank;
                break;
            }
        }
    }

    if (headerIdx < 0) {
        res.error = tr(
            "未检测到可识别的微信、支付宝或银行账单表头。请确认导出的是 CSV 格式账单。",
            "Could not detect a recognized WeChat, Alipay, or Bank CSV header."
        );
        return res;
    }

    // Build existing transaction dedup indices
    std::set<wxString> existingOrderIds;
    std::set<wxString> existingFingerprints;
    const auto existingTrx = TrxModel::instance().find_data_a(TrxModel::WHERE_IS_VALID(true));
    for (const auto& t : existingTrx) {
        if (!t.m_number.empty()) {
            existingOrderIds.insert(t.m_number.Lower());
        }
        const wxString payeeName = t.is_transfer()
            ? AccountModel::instance().get_id_name(t.m_to_account_id_n)
            : PayeeModel::instance().get_id_name(t.m_payee_id_n);
        existingFingerprints.insert(makeFingerprint(t.m_isoDate(), t.m_type.key(), t.m_amount, payeeName));
    }

    const int colTime   = findColIndex(headers, {"交易时间", "记账日期", "日期", "date", "time"});
    const int colType   = findColIndex(headers, {"交易分类", "交易类型", "type", "category"});
    const int colPayee  = findColIndex(headers, {"交易对方", "对方户名", "商户", "payee", "merchant", "counterparty"});
    const int colDesc   = findColIndex(headers, {"商品说明", "商品", "摘要", "备注", "description", "memo", "notes"});
    const int colDir    = findColIndex(headers, {"收/支", "收支", "借贷标志", "direction"});
    const int colAmount = findColIndex(headers, {"金额(元)", "金额", "交易金额", "发生额", "amount"});
    const int colIncome = findColIndex(headers, {"收入金额", "贷方发生额", "credit", "deposit"});
    const int colExpense = findColIndex(headers, {"支出金额", "借方发生额", "debit", "withdrawal"});
    const int colPayMethod = findColIndex(headers, {"支付方式", "收/付款方式", "账户", "account"});
    const int colStatus = findColIndex(headers, {"当前状态", "交易状态", "status"});
    const int colOrder  = findColIndex(headers, {"交易单号", "交易订单号", "流水号", "order", "reference"});
    const int colMemo   = findColIndex(headers, {"备注", "notes", "remark"});

    auto getCol = [](const std::vector<wxString>& cols, int idx) -> wxString {
        if (idx < 0 || static_cast<size_t>(idx) >= cols.size()) return wxEmptyString;
        return cleanCell(cols[static_cast<size_t>(idx)]);
    };

    const wxString orderPrefix = (res.format == BillFormat::WeChat) ? "WX:"
                               : (res.format == BillFormat::Alipay) ? "ALI:"
                               : "CSV:";

    const int64 effectiveDefaultAcct = fallbackAccountId > 0 ? fallbackAccountId : findDefaultAccountId();
    const wxString defaultAcctName = AccountModel::instance().get_id_name(effectiveDefaultAcct);

    std::set<wxString> batchSeenOrders;
    std::set<wxString> batchSeenFps;

    for (size_t i = static_cast<size_t>(headerIdx + 1); i < lines.size(); ++i) {
        wxString ln = lines[i];
        ln.Trim(true).Trim(false);
        if (ln.empty() || ln.StartsWith("---")) continue;

        const auto cols = parseCsvLine(ln);
        if (cols.size() < 3) continue;

        wxString isoDate, isoTime;
        if (!parseDateTimeCell(getCol(cols, colTime), isoDate, isoTime)) {
            continue;
        }
        res.totalDataLines++;

        const wxString status = getCol(cols, colStatus);
        if (status.Contains(wxString::FromUTF8("交易关闭"))
            || status.Contains(wxString::FromUTF8("失败"))
            || status.Contains(wxString::FromUTF8("已撤销"))) {
            res.skippedNeutral++;
            continue;
        }

        const wxString dir = getCol(cols, colDir);
        double amount = 0.0;
        TrxType trxType(TrxType::e_withdrawal);

        if (colIncome >= 0 || colExpense >= 0) {
            const double inc = parseAmountCell(getCol(cols, colIncome));
            const double exp = parseAmountCell(getCol(cols, colExpense));
            if (inc > 0.0) {
                amount = inc;
                trxType = TrxType(TrxType::e_deposit);
            }
            else if (exp > 0.0) {
                amount = exp;
                trxType = TrxType(TrxType::e_withdrawal);
            }
        }

        if (amount <= 0.0 && colAmount >= 0) {
            const wxString rawAmt = getCol(cols, colAmount);
            amount = parseAmountCell(rawAmt);
            if (dir == wxString::FromUTF8("收入") || dir == wxString::FromUTF8("贷") || dir.Lower() == "income") {
                trxType = TrxType(TrxType::e_deposit);
            }
            else if (dir == wxString::FromUTF8("支出") || dir == wxString::FromUTF8("借") || dir.Lower() == "expense") {
                trxType = TrxType(TrxType::e_withdrawal);
            }
            else if (dir == "/" || dir == wxString::FromUTF8("不计收支") || dir == wxString::FromUTF8("中性交易")) {
                if (status.Contains(wxString::FromUTF8("退款"))) {
                    trxType = TrxType(TrxType::e_deposit);
                }
                else {
                    res.skippedNeutral++;
                    continue;
                }
            }
            else if (rawAmt.StartsWith("+")) {
                trxType = TrxType(TrxType::e_deposit);
            }
            else if (rawAmt.StartsWith("-")) {
                trxType = TrxType(TrxType::e_withdrawal);
            }
        }

        if (amount <= 0.0) {
            res.skippedNeutral++;
            continue;
        }

        ParsedBillRow row;
        row.isoDate = isoDate;
        row.isoTime = isoTime;
        row.trxType = trxType;
        row.amount = amount;

        const wxString rawPayee = getCol(cols, colPayee);
        const wxString rawDesc = getCol(cols, colDesc);
        const wxString rawCat = getCol(cols, colType);
        const wxString rawPayMethod = getCol(cols, colPayMethod);
        const wxString rawMemo = getCol(cols, colMemo);
        const wxString rawOrder = getCol(cols, colOrder);

        row.payee = (!rawPayee.empty() && rawPayee != "/") ? rawPayee
                  : (!rawDesc.empty() && rawDesc != "/" ? rawDesc : tr("账单导入商户", "Imported Payee"));

        if (!rawOrder.empty() && rawOrder != "/") {
            row.orderId = orderPrefix + rawOrder;
        }

        // Compose clean notes
        wxString noteParts;
        if (!rawDesc.empty() && rawDesc != "/" && rawDesc != row.payee) {
            noteParts = rawDesc;
        }
        if (!rawMemo.empty() && rawMemo != "/" && rawMemo != rawDesc) {
            if (!noteParts.empty()) noteParts += " | ";
            noteParts += rawMemo;
        }
        if (!rawPayMethod.empty() && rawPayMethod != "/") {
            if (!noteParts.empty()) noteParts += " | ";
            noteParts += rawPayMethod;
        }
        row.notes = noteParts;

        // Match rule for category/payee/account
        const wxString matchText = row.payee + " " + rawDesc + " " + rawCat + " " + rawMemo;
        const ImportRule* matchedRule = matchImportRule(rules, matchText, trxType.key());
        if (matchedRule) {
            row.categoryName = matchedRule->categoryName;
            if (!matchedRule->payeeOverride.empty()) {
                row.payee = matchedRule->payeeOverride;
            }
            if (!matchedRule->accountHint.empty()) {
                row.accountId = findAccountByHint(matchedRule->accountHint, effectiveDefaultAcct);
            }
        }
        else if (!rawCat.empty() && rawCat != "/" && rawCat != wxString::FromUTF8("商户消费")) {
            row.categoryName = rawCat;
        }

        if (row.accountId <= 0) {
            row.accountId = findAccountByHint(rawPayMethod, effectiveDefaultAcct);
        }
        row.accountName = AccountModel::instance().get_id_name(row.accountId);
        if (row.accountName.empty()) row.accountName = defaultAcctName;

        if (!row.categoryName.empty()) {
            row.categoryId = findCategoryByName(row.categoryName);
        }

        // Dedup check (order ID first, then composite fingerprint)
        const wxString fp = makeFingerprint(row.isoDate, row.trxType.key(), row.amount, row.payee);
        if (!row.orderId.empty() && (existingOrderIds.count(row.orderId.Lower()) || batchSeenOrders.count(row.orderId.Lower()))) {
            row.duplicate = true;
            row.selected = false;
            row.duplicateReason = tr("交易单号重复", "Duplicate Order ID");
            res.duplicateCount++;
        }
        else if (existingFingerprints.count(fp) || batchSeenFps.count(fp)) {
            row.duplicate = true;
            row.selected = false;
            row.duplicateReason = tr("同日同额同商户重复", "Duplicate Date+Amount+Payee");
            res.duplicateCount++;
        }
        else {
            if (!row.orderId.empty()) batchSeenOrders.insert(row.orderId.Lower());
            batchSeenFps.insert(fp);
        }

        res.rows.push_back(std::move(row));
    }

    return res;
}

BillImportSummary HaokeBillImporter::commitImport(
    wxSQLite3Database* db,
    const wxString& dbPath,
    const std::vector<ParsedBillRow>& rows,
    int64 fallbackAccountId)
{
    BillImportSummary summary;

    int toImport = 0;
    for (const auto& r : rows) {
        if (r.selected) ++toImport;
    }
    if (toImport == 0) {
        summary.error = tr("没有勾选需要导入的记录。", "No rows selected for import.");
        return summary;
    }

    // Automatic safety snapshot before batch import (Feature 4 integration)
    SnapshotInfo snap;
    wxString snapErr;
    if (HaokeSnapshotManager::createSnapshot(
            db, dbPath,
            wxString::Format(tr("账单批量导入前自动快照 (%d 条)", "Auto snapshot before bill import (%d rows)"), toImport),
            &snap, &snapErr)) {
        summary.snapshotPath = snap.filePath;
    }

    TrxModel::instance().db_savepoint();
    for (const auto& r : rows) {
        if (!r.selected) {
            summary.skippedCount++;
            continue;
        }
        const int64 acctId = r.accountId > 0 ? r.accountId : fallbackAccountId;
        int64 catId = r.categoryId;
        if (catId <= 0 && !r.categoryName.empty()) {
            catId = findOrCreateCategoryByName(r.categoryName);
        }
        wxString err;
        const int64 newId = createStandardTransaction(
            acctId, -1, r.trxType, r.amount,
            r.isoDate, r.isoTime, r.payee, catId,
            r.orderId, r.notes, &err
        );
        if (newId > 0) {
            summary.importedCount++;
        }
        else {
            summary.failedCount++;
            if (summary.error.empty()) summary.error = err;
        }
    }
    TrxModel::instance().db_release_savepoint();
    return summary;
}

} // namespace haoke
