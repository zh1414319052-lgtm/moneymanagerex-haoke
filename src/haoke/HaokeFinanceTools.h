/*******************************************************
 Haoke Community Edition Extension - Features 5, 6, 8
 Credit Card Manager, Monthly Finance Health & Budget Alert,
 and Reimburse / Lend / Borrow Tracker
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include "base/_types.h"
#include <vector>

namespace haoke
{

// ===== Feature 5: Credit Card Billing / Repayment / Interest-Free =====

struct CreditCardConfig
{
    int64  accountId = -1;
    int    billDay = 1;       // 1..28
    int    dueDay = 20;       // 1..28
    double creditLimit = 0.0;
    int64  defaultRepayAccountId = -1;
};

struct CreditCardSummary
{
    CreditCardConfig config;
    wxString accountName;
    double   currentDebt = 0.0;     // Positive means amount owed
    double   billedAmount = 0.0;
    double   unbilledAmount = 0.0;
    double   utilizationPct = 0.0;
    wxString nextDueDateIso;
    int      daysUntilDue = 0;
    int      interestFreeDaysToday = 0;
    bool     isBestCardToday = false;
};

class CreditCardManager
{
public:
    static std::vector<CreditCardConfig> loadConfigs();
    static bool saveConfigs(const std::vector<CreditCardConfig>& configs);
    static std::vector<CreditCardSummary> computeSummaries();
    static int64 repayCard(
        int64 cardAccountId,
        int64 repayFromAccountId,
        double amount,
        const wxString& isoDate,
        const wxString& notes,
        wxString* errOut = nullptr
    );
};

// ===== Feature 6: Monthly Financial Health & Budget Alert =====

enum class BudgetAlertLevel
{
    Safe = 0,     // < 75%
    Warning,      // 75%..99.9%
    Exceeded      // >= 100%
};

struct CategoryBudgetProgress
{
    int64            categoryId = -1;
    wxString         categoryName;
    double           budgetAmount = 0.0;
    double           actualSpent = 0.0;
    double           usedPct = 0.0;
    BudgetAlertLevel level = BudgetAlertLevel::Safe;
};

struct CategorySpendShare
{
    int64    categoryId = -1;
    wxString categoryName;
    double   amount = 0.0;
    double   sharePct = 0.0;
};

struct MonthlyHealthReport
{
    wxString yearMonth; // "YYYY-MM"
    double   income = 0.0;
    double   expense = 0.0;
    double   netSavings = 0.0;
    double   savingsRatePct = 0.0;
    double   prevMonthExpense = 0.0;
    double   momExpenseDeltaPct = 0.0;
    double   totalBudget = 0.0;
    double   totalBudgetUsedPct = 0.0;
    BudgetAlertLevel overallBudgetLevel = BudgetAlertLevel::Safe;
    int      remainingDaysInMonth = 0;
    double   dailySafeSpend = 0.0;
    double   pendingReimburseAmount = 0.0;
    double   adjustedRealExpense = 0.0;
    std::vector<CategoryBudgetProgress> budgetItems;
    std::vector<CategorySpendShare>     topCategories;
};

class FinanceHealthAnalyzer
{
public:
    static MonthlyHealthReport analyzeMonth(int year, int month);
};

// ===== Feature 8: Reimburse / Lend / Borrow Tracker =====

struct ReimburseItem
{
    wxString id;
    int64    transId = -1;
    wxString kind;            // "reimburse", "lend", "borrow"
    wxString counterparty;
    double   expectedAmount = 0.0;
    wxString createdDate;
    wxString status;          // "pending", "settled"
    int64    settledTransId = -1;
    wxString settledDate;
    wxString note;
};

struct ReimburseTotals
{
    double pendingReimburse = 0.0;
    double pendingLend = 0.0;
    double pendingBorrow = 0.0;
    int    pendingCount = 0;
    int    settledCount = 0;
};

class ReimburseManager
{
public:
    static std::vector<ReimburseItem> loadItems();
    static bool saveItems(const std::vector<ReimburseItem>& items);
    static ReimburseTotals computeTotals(const std::vector<ReimburseItem>& items);
    static wxString kindLabel(const wxString& kind);

    static bool addItem(const ReimburseItem& item);
    static bool deleteItem(const wxString& id);

    static bool settleItem(
        const wxString& itemId,
        int64 targetAccountId,
        double settleAmount,
        const wxString& settleDate,
        wxString* errOut = nullptr
    );
};

} // namespace haoke
