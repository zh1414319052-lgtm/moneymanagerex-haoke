/*******************************************************
 Haoke Community Edition Extension - Features 5, 6, 8
 Credit Card Manager, Monthly Finance Health & Budget Alert,
 and Reimburse / Lend / Borrow Tracker
 GNU GPL v2.0
 ********************************************************/

#include "HaokeFinanceTools.h"
#include "HaokeCommon.h"

#include "model/AccountModel.h"
#include "model/BudgetModel.h"
#include "model/BudgetPeriodModel.h"
#include "model/CategoryModel.h"
#include "model/InfoModel.h"
#include "model/TrxModel.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace haoke
{

namespace
{

int daysInMonth(int y, int m)
{
    static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 30;
    int d = kDays[m - 1];
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))) {
        d = 29;
    }
    return d;
}

wxDateTime makeClampedDate(int y, int m, int d)
{
    while (m < 1) { m += 12; --y; }
    while (m > 12) { m -= 12; ++y; }
    const int clamped = std::clamp(d, 1, daysInMonth(y, m));
    return wxDateTime(static_cast<wxDateTime::wxDateTime_t>(clamped),
                      static_cast<wxDateTime::Month>(m - 1),
                      y, 12, 0, 0);
}

int daysBetween(const wxDateTime& from, const wxDateTime& to)
{
    const wxTimeSpan diff = to.Subtract(from);
    return static_cast<int>(diff.GetDays());
}

BudgetAlertLevel classifyAlert(double pct)
{
    if (pct >= 100.0) return BudgetAlertLevel::Exceeded;
    if (pct >= 75.0) return BudgetAlertLevel::Warning;
    return BudgetAlertLevel::Safe;
}

} // namespace

// =========================================================================
// Feature 5: Credit Card Manager
// =========================================================================

std::vector<CreditCardConfig> CreditCardManager::loadConfigs()
{
    std::vector<CreditCardConfig> result;
    const wxString raw = InfoModel::instance().getString(KEY_CREDIT_CARDS, wxEmptyString);
    if (!raw.empty()) {
        rapidjson::Document doc;
        doc.Parse(raw.utf8_str().data());
        if (!doc.HasParseError() && doc.IsArray()) {
            for (auto it = doc.Begin(); it != doc.End(); ++it) {
                if (!it->IsObject()) continue;
                CreditCardConfig cfg;
                if (it->HasMember("accountId") && (*it)["accountId"].IsInt64())
                    cfg.accountId = (*it)["accountId"].GetInt64();
                if (it->HasMember("billDay") && (*it)["billDay"].IsInt())
                    cfg.billDay = std::clamp((*it)["billDay"].GetInt(), 1, 28);
                if (it->HasMember("dueDay") && (*it)["dueDay"].IsInt())
                    cfg.dueDay = std::clamp((*it)["dueDay"].GetInt(), 1, 28);
                if (it->HasMember("creditLimit") && (*it)["creditLimit"].IsNumber())
                    cfg.creditLimit = std::max(0.0, (*it)["creditLimit"].GetDouble());
                if (it->HasMember("defaultRepayAccountId") && (*it)["defaultRepayAccountId"].IsInt64())
                    cfg.defaultRepayAccountId = (*it)["defaultRepayAccountId"].GetInt64();
                if (cfg.accountId > 0) {
                    result.push_back(cfg);
                }
            }
        }
    }

    // Auto-include any open Credit Card accounts that don't yet have explicit config
    std::map<int64, bool> seen;
    for (const auto& c : result) seen[c.accountId] = true;

    for (const auto& acct : AccountModel::instance().find_data_a()) {
        if (!acct.is_open()) continue;
        const wxString lowType = acct.m_type_.Lower();
        const wxString lowName = acct.m_name.Lower();
        if (lowType.Contains("credit") || lowName.Contains(wxString::FromUTF8("信用卡")) || lowName.Contains("credit")) {
            if (!seen.count(acct.m_id)) {
                CreditCardConfig cfg;
                cfg.accountId = acct.m_id;
                cfg.billDay = 5;
                cfg.dueDay = 25;
                cfg.creditLimit = acct.m_credit_limit > 0.0 ? acct.m_credit_limit : 20000.0;
                result.push_back(cfg);
                seen[acct.m_id] = true;
            }
        }
    }
    return result;
}

bool CreditCardManager::saveConfigs(const std::vector<CreditCardConfig>& configs)
{
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartArray();
    for (const auto& c : configs) {
        w.StartObject();
        w.Key("accountId");             w.Int64(c.accountId.GetValue());
        w.Key("billDay");               w.Int(c.billDay);
        w.Key("dueDay");                w.Int(c.dueDay);
        w.Key("creditLimit");           w.Double(c.creditLimit);
        w.Key("defaultRepayAccountId"); w.Int64(c.defaultRepayAccountId.GetValue());
        w.EndObject();
    }
    w.EndArray();
    InfoModel::instance().saveString(KEY_CREDIT_CARDS, wxString::FromUTF8(sb.GetString()));
    return true;
}

std::vector<CreditCardSummary> CreditCardManager::computeSummaries()
{
    std::vector<CreditCardSummary> list;
    const auto configs = loadConfigs();
    if (configs.empty()) return list;

    const wxDateTime today = wxDateTime::Today();
    const int curY = today.GetYear();
    const int curM = static_cast<int>(today.GetMonth()) + 1;
    const int curD = today.GetDay();

    const auto allTrx = TrxModel::instance().find_data_a(TrxModel::WHERE_IS_VALID(true));

    int bestFreeDays = -1;
    size_t bestIdx = 0;

    for (const auto& cfg : configs) {
        const AccountData* acct = AccountModel::instance().get_idN_data_n(cfg.accountId);
        if (!acct) continue;

        CreditCardSummary s;
        s.config = cfg;
        s.accountName = acct->m_name;

        const double bal = AccountModel::instance().get_data_balance(*acct);
        s.currentDebt = bal < 0.0 ? -bal : 0.0;

        // Compute last bill date & previous bill date
        const wxDateTime lastBill = (curD >= cfg.billDay)
            ? makeClampedDate(curY, curM, cfg.billDay)
            : makeClampedDate(curY, curM - 1, cfg.billDay);
        const wxDateTime prevBill = makeClampedDate(
            lastBill.GetYear(),
            static_cast<int>(lastBill.GetMonth()) + 1 - 1,
            cfg.billDay
        );

        // Next due date after lastBill
        wxDateTime nextDue;
        if (cfg.dueDay > cfg.billDay) {
            nextDue = makeClampedDate(lastBill.GetYear(), static_cast<int>(lastBill.GetMonth()) + 1, cfg.dueDay);
        }
        else {
            nextDue = makeClampedDate(lastBill.GetYear(), static_cast<int>(lastBill.GetMonth()) + 1 + 1, cfg.dueDay);
        }
        if (daysBetween(today, nextDue) < 0) {
            nextDue = makeClampedDate(nextDue.GetYear(), static_cast<int>(nextDue.GetMonth()) + 1 + 1, cfg.dueDay);
        }

        s.nextDueDateIso = nextDue.FormatISODate();
        s.daysUntilDue = std::max(0, daysBetween(today, nextDue));

        // Interest-free days if swiping today: next statement date after today -> its due date
        const wxDateTime nextBillAfterToday = (curD < cfg.billDay)
            ? makeClampedDate(curY, curM, cfg.billDay)
            : makeClampedDate(curY, curM + 1, cfg.billDay);
        const wxDateTime dueForTodaySwipe = (cfg.dueDay > cfg.billDay)
            ? makeClampedDate(nextBillAfterToday.GetYear(), static_cast<int>(nextBillAfterToday.GetMonth()) + 1, cfg.dueDay)
            : makeClampedDate(nextBillAfterToday.GetYear(), static_cast<int>(nextBillAfterToday.GetMonth()) + 1 + 1, cfg.dueDay);
        s.interestFreeDaysToday = std::max(0, daysBetween(today, dueForTodaySwipe));

        // Sum billed (prevBill..lastBill] and unbilled (lastBill..today] outflows on this card
        const wxString prevBillIso = prevBill.FormatISODate();
        const wxString lastBillIso = lastBill.FormatISODate();
        const wxString todayIso = today.FormatISODate();

        double billedOut = 0.0;
        double unbilledOut = 0.0;
        for (const auto& t : allTrx) {
            const wxString dIso = t.m_isoDate();
            double delta = 0.0;
            if (t.m_account_id == cfg.accountId) {
                if (t.is_withdrawal() || t.is_transfer()) delta = t.m_amount;
                else if (t.is_deposit()) delta = -t.m_amount;
            }
            else if (t.is_transfer() && t.m_to_account_id_n == cfg.accountId) {
                delta = -t.m_to_amount;
            }
            else {
                continue;
            }

            if (dIso > prevBillIso && dIso <= lastBillIso) {
                billedOut += delta;
            }
            else if (dIso > lastBillIso && dIso <= todayIso) {
                unbilledOut += delta;
            }
        }
        s.billedAmount = std::max(0.0, billedOut);
        s.unbilledAmount = std::max(0.0, unbilledOut);

        const double limit = cfg.creditLimit > 0.0 ? cfg.creditLimit : acct->m_credit_limit;
        if (limit > 0.0) {
            s.utilizationPct = std::min(999.9, (s.currentDebt / limit) * 100.0);
        }

        if (s.interestFreeDaysToday > bestFreeDays) {
            bestFreeDays = s.interestFreeDaysToday;
            bestIdx = list.size();
        }
        list.push_back(std::move(s));
    }

    if (!list.empty()) {
        list[bestIdx].isBestCardToday = true;
    }
    return list;
}

int64 CreditCardManager::repayCard(
    int64 cardAccountId,
    int64 repayFromAccountId,
    double amount,
    const wxString& isoDate,
    const wxString& notes,
    wxString* errOut)
{
    const wxString finalNotes = notes.empty()
        ? tr("信用卡一键还款", "Credit Card One-Click Repayment")
        : notes;
    return createStandardTransaction(
        repayFromAccountId,
        cardAccountId,
        TrxType(TrxType::e_transfer),
        amount,
        isoDate,
        "12:00:00",
        wxEmptyString,
        -1,
        wxEmptyString,
        finalNotes,
        errOut
    );
}

// =========================================================================
// Feature 6: Monthly Financial Health & Budget Alert
// =========================================================================

MonthlyHealthReport FinanceHealthAnalyzer::analyzeMonth(int year, int month)
{
    MonthlyHealthReport rep;
    rep.yearMonth = wxString::Format("%04d-%02d", year, month);
    const wxString startIso = wxString::Format("%04d-%02d-01", year, month);
    const wxString endIso = wxString::Format("%04d-%02d-%02d", year, month, daysInMonth(year, month));

    int prevY = year;
    int prevM = month - 1;
    if (prevM < 1) { prevM = 12; --prevY; }
    const wxString prevStartIso = wxString::Format("%04d-%02d-01", prevY, prevM);
    const wxString prevEndIso = wxString::Format("%04d-%02d-%02d", prevY, prevM, daysInMonth(prevY, prevM));

    std::map<int64, double> spendByCat;
    const auto allTrx = TrxModel::instance().find_data_a(TrxModel::WHERE_IS_VALID(true));

    for (const auto& t : allTrx) {
        if (t.is_transfer()) continue;
        const wxString dIso = t.m_isoDate();
        if (dIso >= startIso && dIso <= endIso) {
            if (t.is_deposit()) {
                rep.income += t.m_amount;
            }
            else if (t.is_withdrawal()) {
                rep.expense += t.m_amount;
                const auto splits = TrxModel::instance().find_id_tp_a(t.m_id);
                if (!splits.empty()) {
                    for (const auto& sp : splits) {
                        spendByCat[sp.m_category_id] += std::fabs(sp.m_amount);
                    }
                }
                else {
                    spendByCat[t.m_category_id_n] += t.m_amount;
                }
            }
        }
        else if (dIso >= prevStartIso && dIso <= prevEndIso) {
            if (t.is_withdrawal()) {
                rep.prevMonthExpense += t.m_amount;
            }
        }
    }

    rep.netSavings = rep.income - rep.expense;
    if (rep.income > 0.0) {
        rep.savingsRatePct = (rep.netSavings / rep.income) * 100.0;
    }
    if (rep.prevMonthExpense > 0.0) {
        rep.momExpenseDeltaPct = ((rep.expense - rep.prevMonthExpense) / rep.prevMonthExpense) * 100.0;
    }

    // Pending reimbursable items created in this month (for adjusted real spending)
    for (const auto& rItem : ReimburseManager::loadItems()) {
        if (rItem.status == "pending" && rItem.kind == "reimburse"
            && rItem.createdDate.StartsWith(rep.yearMonth)) {
            rep.pendingReimburseAmount += rItem.expectedAmount;
        }
    }
    rep.adjustedRealExpense = std::max(0.0, rep.expense - rep.pendingReimburseAmount);

    // Budget progress: prefer monthly budget "YYYY-MM", fallback to yearly "YYYY"
    int64 bpId = BudgetPeriodModel::instance().get_name_id_n(rep.yearMonth);
    bool isMonthlyBudget = (bpId > 0);
    if (bpId <= 0) {
        bpId = BudgetPeriodModel::instance().get_name_id_n(wxString::Format("%04d", year));
    }

    if (bpId > 0) {
        for (const auto& bd : BudgetModel::instance().find_data_a(
                 BudgetCol::WHERE_BUDGETYEARID(OP_EQ, bpId))) {
            if (!bd.m_active) continue;
            // In MMEX negative budget values represent expense budgets, positive represent income budgets;
            // users sometimes also enter positive values for expense categories. Take abs for expense categories.
            double monthlyBudget = isMonthlyBudget ? std::fabs(bd.m_amount) : std::fabs(bd.amount_per_month());
            if (monthlyBudget <= 0.0) continue;

            // Skip income-only categories if budget > 0 and category has 0 spending and name looks like Income
            const wxString catFullName = CategoryModel::instance().get_id_fullname(bd.m_category_id);
            const double spent = spendByCat.count(bd.m_category_id) ? spendByCat[bd.m_category_id] : 0.0;
            if (bd.m_amount > 0.0 && spent == 0.0
                && (catFullName.Lower().Contains("income") || catFullName.Contains(wxString::FromUTF8("收入"))
                    || catFullName.Contains(wxString::FromUTF8("工资")))) {
                continue;
            }

            CategoryBudgetProgress bp;
            bp.categoryId = bd.m_category_id;
            bp.categoryName = catFullName.empty() ? tr("未分类", "Uncategorized") : catFullName;
            bp.budgetAmount = monthlyBudget;
            bp.actualSpent = spent;
            bp.usedPct = (spent / monthlyBudget) * 100.0;
            bp.level = classifyAlert(bp.usedPct);
            rep.totalBudget += monthlyBudget;
            rep.budgetItems.push_back(std::move(bp));
        }

        std::sort(rep.budgetItems.begin(), rep.budgetItems.end(),
                  [](const CategoryBudgetProgress& a, const CategoryBudgetProgress& b) {
                      return a.usedPct > b.usedPct;
                  });
    }

    if (rep.totalBudget > 0.0) {
        rep.totalBudgetUsedPct = (rep.expense / rep.totalBudget) * 100.0;
        rep.overallBudgetLevel = classifyAlert(rep.totalBudgetUsedPct);
    }

    // Remaining days & daily safe spend
    const wxDateTime today = wxDateTime::Today();
    const int totalDays = daysInMonth(year, month);
    if (today.GetYear() == year && (static_cast<int>(today.GetMonth()) + 1) == month) {
        rep.remainingDaysInMonth = std::max(1, totalDays - today.GetDay() + 1);
    }
    else {
        rep.remainingDaysInMonth = totalDays;
    }
    if (rep.totalBudget > 0.0) {
        rep.dailySafeSpend = std::max(0.0, (rep.totalBudget - rep.expense) / static_cast<double>(rep.remainingDaysInMonth));
    }

    // Top spending categories
    for (const auto& kv : spendByCat) {
        if (kv.second <= 0.0) continue;
        CategorySpendShare share;
        share.categoryId = kv.first;
        share.categoryName = kv.first > 0
            ? CategoryModel::instance().get_id_fullname(kv.first)
            : tr("未分类", "Uncategorized");
        if (share.categoryName.empty()) share.categoryName = tr("未分类", "Uncategorized");
        share.amount = kv.second;
        share.sharePct = rep.expense > 0.0 ? (kv.second / rep.expense) * 100.0 : 0.0;
        rep.topCategories.push_back(std::move(share));
    }
    std::sort(rep.topCategories.begin(), rep.topCategories.end(),
              [](const CategorySpendShare& a, const CategorySpendShare& b) {
                  return a.amount > b.amount;
              });
    if (rep.topCategories.size() > 8) {
        rep.topCategories.resize(8);
    }
    return rep;
}

// =========================================================================
// Feature 8: Reimburse / Lend / Borrow Tracker
// =========================================================================

std::vector<ReimburseItem> ReimburseManager::loadItems()
{
    std::vector<ReimburseItem> items;
    const wxString raw = InfoModel::instance().getString(KEY_REIMBURSE, wxEmptyString);
    if (raw.empty()) return items;

    rapidjson::Document doc;
    doc.Parse(raw.utf8_str().data());
    if (doc.HasParseError() || !doc.IsArray()) return items;

    for (auto it = doc.Begin(); it != doc.End(); ++it) {
        if (!it->IsObject()) continue;
        ReimburseItem item;
        if (it->HasMember("id") && (*it)["id"].IsString())
            item.id = wxString::FromUTF8((*it)["id"].GetString());
        if (it->HasMember("transId") && (*it)["transId"].IsInt64())
            item.transId = (*it)["transId"].GetInt64();
        if (it->HasMember("kind") && (*it)["kind"].IsString())
            item.kind = wxString::FromUTF8((*it)["kind"].GetString());
        if (it->HasMember("counterparty") && (*it)["counterparty"].IsString())
            item.counterparty = wxString::FromUTF8((*it)["counterparty"].GetString());
        if (it->HasMember("expectedAmount") && (*it)["expectedAmount"].IsNumber())
            item.expectedAmount = (*it)["expectedAmount"].GetDouble();
        if (it->HasMember("createdDate") && (*it)["createdDate"].IsString())
            item.createdDate = wxString::FromUTF8((*it)["createdDate"].GetString());
        if (it->HasMember("status") && (*it)["status"].IsString())
            item.status = wxString::FromUTF8((*it)["status"].GetString());
        if (it->HasMember("settledTransId") && (*it)["settledTransId"].IsInt64())
            item.settledTransId = (*it)["settledTransId"].GetInt64();
        if (it->HasMember("settledDate") && (*it)["settledDate"].IsString())
            item.settledDate = wxString::FromUTF8((*it)["settledDate"].GetString());
        if (it->HasMember("note") && (*it)["note"].IsString())
            item.note = wxString::FromUTF8((*it)["note"].GetString());
        if (!item.id.empty()) {
            if (item.status.empty()) item.status = "pending";
            if (item.kind.empty()) item.kind = "reimburse";
            items.push_back(std::move(item));
        }
    }
    return items;
}

bool ReimburseManager::saveItems(const std::vector<ReimburseItem>& items)
{
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartArray();
    for (const auto& item : items) {
        w.StartObject();
        w.Key("id");             w.String(item.id.utf8_str().data());
        w.Key("transId");        w.Int64(item.transId.GetValue());
        w.Key("kind");           w.String(item.kind.utf8_str().data());
        w.Key("counterparty");   w.String(item.counterparty.utf8_str().data());
        w.Key("expectedAmount"); w.Double(item.expectedAmount);
        w.Key("createdDate");    w.String(item.createdDate.utf8_str().data());
        w.Key("status");         w.String(item.status.utf8_str().data());
        w.Key("settledTransId"); w.Int64(item.settledTransId.GetValue());
        w.Key("settledDate");    w.String(item.settledDate.utf8_str().data());
        w.Key("note");           w.String(item.note.utf8_str().data());
        w.EndObject();
    }
    w.EndArray();
    InfoModel::instance().saveString(KEY_REIMBURSE, wxString::FromUTF8(sb.GetString()));
    return true;
}

ReimburseTotals ReimburseManager::computeTotals(const std::vector<ReimburseItem>& items)
{
    ReimburseTotals t;
    for (const auto& item : items) {
        if (item.status == "settled") {
            t.settledCount++;
        }
        else {
            t.pendingCount++;
            if (item.kind == "reimburse") t.pendingReimburse += item.expectedAmount;
            else if (item.kind == "lend") t.pendingLend += item.expectedAmount;
            else if (item.kind == "borrow") t.pendingBorrow += item.expectedAmount;
        }
    }
    return t;
}

wxString ReimburseManager::kindLabel(const wxString& kind)
{
    if (kind == "reimburse") return tr("待报销", "Reimburse");
    if (kind == "lend")      return tr("借出/应收", "Lent (Receivable)");
    if (kind == "borrow")    return tr("借入/应付", "Borrowed (Payable)");
    return kind;
}

bool ReimburseManager::addItem(const ReimburseItem& item)
{
    auto items = loadItems();
    ReimburseItem copy = item;
    if (copy.id.empty()) {
        const wxDateTime now = wxDateTime::Now();
        copy.id = wxString::Format("rmb_%lld_%03d",
            static_cast<long long>(now.GetTicks()),
            static_cast<int>(now.GetMillisecond()));
    }
    if (copy.createdDate.empty()) {
        copy.createdDate = mmDate::today().isoDate();
    }
    if (copy.status.empty()) {
        copy.status = "pending";
    }
    items.insert(items.begin(), std::move(copy));
    return saveItems(items);
}

bool ReimburseManager::deleteItem(const wxString& id)
{
    auto items = loadItems();
    const auto oldSize = items.size();
    items.erase(std::remove_if(items.begin(), items.end(), [&](const ReimburseItem& i) {
        return i.id == id;
    }), items.end());
    if (items.size() == oldSize) return false;
    return saveItems(items);
}

bool ReimburseManager::settleItem(
    const wxString& itemId,
    int64 targetAccountId,
    double settleAmount,
    const wxString& settleDate,
    wxString* errOut)
{
    auto items = loadItems();
    for (auto& item : items) {
        if (item.id != itemId) continue;
        if (item.status == "settled") {
            if (errOut) *errOut = tr("该记录已核销。", "This entry is already settled.");
            return false;
        }

        const TrxType settleType = (item.kind == "borrow")
            ? TrxType(TrxType::e_withdrawal)
            : TrxType(TrxType::e_deposit);
        const wxString notePrefix = (item.kind == "reimburse")
            ? tr("报销到账核销: ", "Reimbursement Settled: ")
            : (item.kind == "lend" ? tr("收回借款核销: ", "Loan Repaid: ")
                                   : tr("归还借款核销: ", "Debt Repaid: "));

        const int64 settleTrxId = createStandardTransaction(
            targetAccountId,
            -1,
            settleType,
            settleAmount > 0.0 ? settleAmount : item.expectedAmount,
            settleDate.empty() ? mmDate::today().isoDate() : settleDate,
            "12:00:00",
            item.counterparty.empty() ? tr("报销/往来核销", "Settlement") : item.counterparty,
            -1,
            wxEmptyString,
            notePrefix + item.note,
            errOut
        );
        if (settleTrxId <= 0) {
            return false;
        }

        item.status = "settled";
        item.settledTransId = settleTrxId;
        item.settledDate = settleDate.empty() ? mmDate::today().isoDate() : settleDate;
        return saveItems(items);
    }

    if (errOut) *errOut = tr("未找到指定的往来记录。", "Entry not found.");
    return false;
}

} // namespace haoke
