/*******************************************************
 Haoke Community Edition Extension - Common Helpers
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include "base/_constants.h"
#include "data/_DataEnum.h"
#include <cstdint>
#include <string>
#include <vector>

namespace haoke
{

// INFOTABLE JSON storage keys shared across Windows, macOS, and Android.
extern const char* KEY_IMPORT_RULES;
extern const char* KEY_QUICK_TEMPLATES;
extern const char* KEY_CREDIT_CARDS;
extern const char* KEY_REIMBURSE;

struct ImportRule
{
    wxString keyword;
    wxString categoryName;
    wxString payeeOverride;
    wxString accountHint;
    wxString trxType; // "", "Withdrawal", "Deposit", "Transfer"
    bool enabled = true;
};

wxString tr(const char* zhUtf8, const char* en);

bool readTextFileAutoEncoding(
    const wxString& filePath,
    wxString& outText,
    wxString* detectedEncoding = nullptr
);

std::string sha256Bytes(const uint8_t* data, size_t len);
wxString sha256File(const wxString& filePath);
wxString formatFileSize(uint64_t bytes);
wxString formatMoney(double amount);
wxString escapeSqlLiteral(const wxString& value);

// MMEX model helpers (compatible with standard .mmb schema)
int64 findDefaultAccountId();
int64 findAccountByHint(const wxString& hint, int64 fallbackAccountId = -1);
int64 findOrCreateCategoryByName(const wxString& namePath);
int64 findCategoryByName(const wxString& namePath);
int64 findOrCreatePayeeByName(const wxString& name, int64 defaultCategoryId = -1);

int64 createStandardTransaction(
    int64 accountId,
    int64 toAccountId,
    TrxType trxType,
    double amount,
    const wxString& isoDate,
    const wxString& isoTime,
    const wxString& payeeName,
    int64 categoryId,
    const wxString& transNumber,
    const wxString& notes,
    wxString* errOut = nullptr
);

// Shared keyword auto-classification rules (HAOKE_IMPORT_RULES_V1)
std::vector<ImportRule> getDefaultImportRules();
std::vector<ImportRule> loadImportRules();
bool saveImportRules(const std::vector<ImportRule>& rules);
const ImportRule* matchImportRule(
    const std::vector<ImportRule>& rules,
    const wxString& textToMatch,
    const wxString& trxTypeKey = wxEmptyString
);

// Feature 7: Receipt image compression helper
bool isSupportedImageExtension(const wxString& extLower);
bool compressReceiptImage(
    const wxString& srcPath,
    const wxString& dstPath,
    int maxDimension = 1280,
    int jpegQuality = 78,
    uint64_t* outSrcBytes = nullptr,
    uint64_t* outDstBytes = nullptr,
    wxString* errOut = nullptr
);

} // namespace haoke
