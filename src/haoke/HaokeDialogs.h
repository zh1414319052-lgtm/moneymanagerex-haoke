/*******************************************************
 Haoke Community Edition Extension - Unified Desktop Dialogs
 Windows & macOS (wxWidgets 3.3+)
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include "base/_types.h"
#include "HaokeBillImporter.h"
#include "HaokeLanSync.h"
#include "HaokeSnapshotManager.h"
#include <functional>

namespace haoke
{

struct FrameBridge
{
    wxSQLite3Database* db = nullptr;
    wxString dbPath;
    std::function<void()> onDataChanged;
    std::function<bool(const wxString& sourceFile, const wxString& reason, wxString& outErr)> onReplaceDatabase;
};

// Feature 3: Quick Entry + Templates + Smart Offline Parser
class HaokeQuickEntryDialog : public wxDialog
{
public:
    HaokeQuickEntryDialog(wxWindow* parent, FrameBridge bridge);
    bool didModifyData() const { return m_modified; }

private:
    void buildUi();
    void rebuildTemplateButtons();
    void populateChoices();
    void updateTransferState();
    bool saveCurrentEntry(bool keepOpen);

    FrameBridge m_bridge;
    bool m_modified = false;

    wxPanel* m_tplPanel = nullptr;
    wxBoxSizer* m_tplSizer = nullptr;
    wxTextCtrl* m_smartInput = nullptr;
    wxChoice* m_typeChoice = nullptr;
    wxDatePickerCtrl* m_datePicker = nullptr;
    wxTextCtrl* m_amountCtrl = nullptr;
    wxChoice* m_accountChoice = nullptr;
    wxChoice* m_toAccountChoice = nullptr;
    wxChoice* m_categoryChoice = nullptr;
    wxTextCtrl* m_payeeCtrl = nullptr;
    wxTextCtrl* m_notesCtrl = nullptr;

    std::vector<int64> m_accountIds;
    std::vector<int64> m_categoryIds;
};

// Feature 1: WeChat / Alipay / Bank CSV Smart Importer
class HaokeBillImportDialog : public wxDialog
{
public:
    HaokeBillImportDialog(wxWindow* parent, FrameBridge bridge);
    bool didModifyData() const { return m_modified; }

private:
    void buildUi();
    void loadCsvFile(const wxString& path);
    void refreshList();
    void openRulesEditor();

    FrameBridge m_bridge;
    bool m_modified = false;
    wxString m_currentFilePath;
    std::vector<int64> m_accountIds;
    std::vector<ParsedBillRow> m_rows;

    wxStaticText* m_fileStatusLabel = nullptr;
    wxChoice* m_defaultAccountChoice = nullptr;
    wxListCtrl* m_listCtrl = nullptr;
    wxStaticText* m_summaryLabel = nullptr;
};

// Feature 2: Zero-Cloud LAN Direct Sync Server Dialog
class HaokeLanSyncDialog : public wxDialog
{
public:
    HaokeLanSyncDialog(wxWindow* parent, FrameBridge bridge);
    ~HaokeLanSyncDialog() override;

private:
    void buildUi();
    void startServerAndRenderQr();
    void appendLog(const wxString& line);

    FrameBridge m_bridge;
    HaokeLanSyncServer m_server;

    wxStaticBitmap* m_qrBitmap = nullptr;
    wxStaticText* m_endpointLabel = nullptr;
    wxStaticText* m_pinLabel = nullptr;
    wxTextCtrl* m_pairUriCtrl = nullptr;
    wxTextCtrl* m_logCtrl = nullptr;
};

// Feature 6: Monthly Financial Health & Budget Alert Dashboard
class HaokeHealthDashboardDialog : public wxDialog
{
public:
    HaokeHealthDashboardDialog(wxWindow* parent);

private:
    void buildUi();
    void refreshReport();

    wxSpinCtrl* m_yearSpin = nullptr;
    wxChoice* m_monthChoice = nullptr;
    wxStaticText* m_incomeVal = nullptr;
    wxStaticText* m_expenseVal = nullptr;
    wxStaticText* m_savingsVal = nullptr;
    wxStaticText* m_momVal = nullptr;
    wxStaticText* m_dailySafeVal = nullptr;
    wxStaticText* m_realSpendVal = nullptr;
    wxGauge* m_budgetGauge = nullptr;
    wxStaticText* m_budgetStatusLabel = nullptr;
    wxListCtrl* m_budgetList = nullptr;
    wxListCtrl* m_topCatList = nullptr;
};

// Feature 5: Credit Card Billing, Interest-Free & One-Click Repayment
class HaokeCreditCardDialog : public wxDialog
{
public:
    HaokeCreditCardDialog(wxWindow* parent, FrameBridge bridge);
    bool didModifyData() const { return m_modified; }

private:
    void buildUi();
    void refreshCards();
    void editOrAddCardConfig(bool editSelected);
    void repaySelectedCard();

    FrameBridge m_bridge;
    bool m_modified = false;
    wxStaticText* m_bestBanner = nullptr;
    wxListCtrl* m_listCtrl = nullptr;
    std::vector<int64> m_listedAccountIds;
};

// Feature 8: Reimburse / Lend / Borrow Tracker
class HaokeReimburseDialog : public wxDialog
{
public:
    HaokeReimburseDialog(wxWindow* parent, FrameBridge bridge);
    bool didModifyData() const { return m_modified; }

private:
    void buildUi();
    void refreshList();
    void addNewEntry();
    void settleSelected();
    void deleteSelected();

    FrameBridge m_bridge;
    bool m_modified = false;
    wxChoice* m_filterChoice = nullptr;
    wxStaticText* m_summaryLabel = nullptr;
    wxListCtrl* m_listCtrl = nullptr;
    std::vector<wxString> m_listedIds;
};

// Feature 4: Local Snapshot & Time-Machine Rollback Manager
class HaokeSnapshotDialog : public wxDialog
{
public:
    HaokeSnapshotDialog(wxWindow* parent, FrameBridge bridge);

private:
    void buildUi();
    void refreshList();
    void createManualSnapshot();
    void restoreSelectedSnapshot();
    void deleteSelectedSnapshot();

    FrameBridge m_bridge;
    wxStaticText* m_dirLabel = nullptr;
    wxListCtrl* m_listCtrl = nullptr;
    std::vector<SnapshotInfo> m_snapshots;
};

} // namespace haoke
