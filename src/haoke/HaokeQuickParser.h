/*******************************************************
 Haoke Community Edition Extension - Feature 3
 Quick Templates & Offline Smart Natural-Language / SMS Parser
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include "data/_DataEnum.h"
#include <vector>

namespace haoke
{

struct QuickTemplate
{
    wxString id;
    wxString name;
    wxString trxType;   // "Withdrawal", "Deposit", "Transfer"
    double   amount = 0.0;
    int64    accountId = -1;
    int64    toAccountId = -1;
    int64    categoryId = -1;
    wxString payeeName;
    wxString notes;
};

struct QuickParsedEntry
{
    bool     valid = false;
    TrxType  trxType = TrxType(TrxType::e_withdrawal);
    double   amount = 0.0;
    wxString isoDate;
    wxString payeeName;
    wxString accountHint;
    int64    accountId = -1;
    int64    categoryId = -1;
    wxString categoryName;
    wxString notes;
};

class HaokeQuickParser
{
public:
    static std::vector<QuickTemplate> loadTemplates();
    static bool saveTemplates(const std::vector<QuickTemplate>& templates);
    static QuickParsedEntry parseText(const wxString& rawInput);
};

} // namespace haoke
