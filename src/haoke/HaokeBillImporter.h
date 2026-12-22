/*******************************************************
 Haoke Community Edition Extension - Feature 1
 WeChat / Alipay / Bank CSV Smart Importer with Dedup & Rules
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include "data/_DataEnum.h"
#include "HaokeCommon.h"
#include <vector>

namespace haoke
{

enum class BillFormat
{
    Unknown = 0,
    WeChat,
    Alipay,
    GenericBank
};

struct ParsedBillRow
{
    bool     selected = true;
    bool     duplicate = false;
    wxString duplicateReason;
    wxString isoDate;
    wxString isoTime;
    TrxType  trxType = TrxType(TrxType::e_withdrawal);
    double   amount = 0.0;
    wxString payee;
    wxString categoryName;
    int64    categoryId = -1;
    wxString accountName;
    int64    accountId = -1;
    wxString orderId;
    wxString notes;
};

struct BillParseResult
{
    BillFormat format = BillFormat::Unknown;
    wxString   detectedEncoding;
    int        totalDataLines = 0;
    int        skippedNeutral = 0;
    int        duplicateCount = 0;
    std::vector<ParsedBillRow> rows;
    wxString   error;
};

struct BillImportSummary
{
    int      importedCount = 0;
    int      skippedCount = 0;
    int      failedCount = 0;
    wxString snapshotPath;
    wxString error;
};

class HaokeBillImporter
{
public:
    static wxString formatDisplayName(BillFormat fmt);
    static std::vector<wxString> parseCsvLine(const wxString& line);

    static BillParseResult parseFile(
        const wxString& filePath,
        int64 fallbackAccountId,
        const std::vector<ImportRule>& rules
    );

    static BillImportSummary commitImport(
        wxSQLite3Database* db,
        const wxString& dbPath,
        const std::vector<ParsedBillRow>& rows,
        int64 fallbackAccountId
    );
};

} // namespace haoke
