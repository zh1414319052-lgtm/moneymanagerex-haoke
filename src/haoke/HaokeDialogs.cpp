/*******************************************************
 Haoke Community Edition Extension - Unified Desktop Dialogs
 Windows & macOS (wxWidgets 3.3+)
 GNU GPL v2.0
 ********************************************************/

#include "HaokeDialogs.h"
#include "HaokeBillImporter.h"
#include "HaokeCommon.h"
#include "HaokeFinanceTools.h"
#include "HaokeQrCode.h"
#include "HaokeQuickParser.h"
#include "HaokeSnapshotManager.h"

#include "model/AccountModel.h"
#include "model/CategoryModel.h"
#include "model/PayeeModel.h"
#include "model/TrxModel.h"
#include "util/mmPath.h"

#include <wx/clipbrd.h>
#include <wx/filedlg.h>
#include <wx/textdlg.h>

#include <algorithm>
#include <cmath>

namespace haoke
{

namespace
{

void populateAccountChoice(wxChoice* choice, std::vector<int64>& ids, int64 selectedId = -1)
{
    choice->Clear();
    ids.clear();
    int selIdx = 0;
    const auto accounts = AccountModel::instance().find_data_a();
    for (const auto& a : accounts) {
        if (!a.is_open()) continue;
        if (a.m_id == selectedId) selIdx = static_cast<int>(ids.size());
        choice->Append(a.m_name);
        ids.push_back(a.m_id);
    }
    if (!ids.empty()) choice->SetSelection(selIdx);
}

void populateCategoryChoice(wxChoice* choice, std::vector<int64>& ids, int64 selectedId = -1)
{
    choice->Clear();
    ids.clear();
    choice->Append(tr("（不指定分类）", "(Uncategorized)"));
    ids.push_back(-1);

    int selIdx = 0;
    const auto catMap = CategoryModel::instance().find_all_id_mFullname(true);
    for (const auto& kv : catMap) {
        if (kv.second == selectedId) selIdx = static_cast<int>(ids.size());
        choice->Append(kv.first);
        ids.push_back(kv.second);
    }
    choice->SetSelection(selIdx);
}

int findIndexOfId(const std::vector<int64>& ids, int64 target)
{
    for (size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] == target) return static_cast<int>(i);
    }
    return -1;
}

} // namespace

// =========================================================================
// Feature 3: HaokeQuickEntryDialog
// =========================================================================

HaokeQuickEntryDialog::HaokeQuickEntryDialog(wxWindow* parent, FrameBridge bridge)
    : wxDialog(parent, wxID_ANY, tr("极速记账与智能识别", "Quick Entry & Smart Parser"),
               wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_bridge(std::move(bridge))
{
    SetIcon(mmPath::getProgramIcon());
    buildUi();
    populateChoices();
    rebuildTemplateButtons();
    updateTransferState();
    SetMinSize(FromDIP(wxSize(620, 500)));
    Fit();
    CentreOnParent();
}

void HaokeQuickEntryDialog::buildUi()
{
    auto* root = new wxBoxSizer(wxVERTICAL);

    // 1. Quick Templates strip
    auto* tplBox = new wxStaticBoxSizer(wxVERTICAL, this, tr("常用快捷模板（点击一键填充）", "Quick Templates (Click to Fill)"));
    m_tplPanel = new wxPanel(this);
    m_tplSizer = new wxBoxSizer(wxHORIZONTAL);
    m_tplPanel->SetSizer(m_tplSizer);
    tplBox->Add(m_tplPanel, 0, wxEXPAND | wxALL, 4);

    auto* tplOps = new wxBoxSizer(wxHORIZONTAL);
    auto* saveTplBtn = new wxButton(this, wxID_ANY, tr("将当前表单存为模板", "Save Current as Template"));
    auto* resetTplBtn = new wxButton(this, wxID_ANY, tr("管理/删除模板", "Manage Templates"));
    tplOps->Add(saveTplBtn, 0, wxRIGHT, 6);
    tplOps->Add(resetTplBtn, 0);
    tplBox->Add(tplOps, 0, wxLEFT | wxRIGHT | wxBOTTOM, 4);
    root->Add(tplBox, 0, wxEXPAND | wxALL, 8);

    // 2. Smart Offline Natural Language / SMS Parser
    auto* smartBox = new wxStaticBoxSizer(wxVERTICAL, this,
        tr("离线智能粘贴识别（支持自然语言 / 银行微信支付宝短信，零联网）",
           "Offline Smart Paste Parser (Natural Language / Bank SMS, 100% Local)"));
    m_smartInput = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, FromDIP(wxSize(-1, 56)), wxTE_MULTILINE);
    m_smartInput->SetHint(tr("例如：昨天 瑞幸咖啡 18.5 微信  或粘贴银行/微信扣款短信",
                             "e.g. yesterday coffee 5.50 or paste bank/payment SMS"));
    auto* smartRow = new wxBoxSizer(wxHORIZONTAL);
    smartRow->Add(m_smartInput, 1, wxEXPAND | wxRIGHT, 6);
    auto* parseBtn = new wxButton(this, wxID_ANY, tr("智能识别", "Parse"));
    smartRow->Add(parseBtn, 0, wxALIGN_CENTER_VERTICAL);
    smartBox->Add(smartRow, 0, wxEXPAND | wxALL, 4);
    root->Add(smartBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    // 3. Structured Entry Form
    auto* formBox = new wxStaticBoxSizer(wxVERTICAL, this, tr("交易明细", "Transaction Details"));
    auto* grid = new wxFlexGridSizer(2, 6, 10);
    grid->AddGrowableCol(1, 1);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("交易类型：", "Type:")), 0, wxALIGN_CENTER_VERTICAL);
    m_typeChoice = new wxChoice(this, wxID_ANY);
    m_typeChoice->Append(tr("支出 (Withdrawal)", "Withdrawal"));
    m_typeChoice->Append(tr("收入 (Deposit)", "Deposit"));
    m_typeChoice->Append(tr("转账 (Transfer)", "Transfer"));
    m_typeChoice->SetSelection(0);
    grid->Add(m_typeChoice, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("日期：", "Date:")), 0, wxALIGN_CENTER_VERTICAL);
    m_datePicker = new wxDatePickerCtrl(this, wxID_ANY, wxDateTime::Today(), wxDefaultPosition, wxDefaultSize, wxDP_DROPDOWN | wxDP_SHOWCENTURY);
    grid->Add(m_datePicker, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("金额：", "Amount:")), 0, wxALIGN_CENTER_VERTICAL);
    m_amountCtrl = new wxTextCtrl(this, wxID_ANY);
    grid->Add(m_amountCtrl, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("账户：", "Account:")), 0, wxALIGN_CENTER_VERTICAL);
    m_accountChoice = new wxChoice(this, wxID_ANY);
    grid->Add(m_accountChoice, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("转入账户（仅转账）：", "To Account (Transfer):")), 0, wxALIGN_CENTER_VERTICAL);
    m_toAccountChoice = new wxChoice(this, wxID_ANY);
    grid->Add(m_toAccountChoice, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("分类：", "Category:")), 0, wxALIGN_CENTER_VERTICAL);
    m_categoryChoice = new wxChoice(this, wxID_ANY);
    grid->Add(m_categoryChoice, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("交易对方/商户：", "Payee / Merchant:")), 0, wxALIGN_CENTER_VERTICAL);
    m_payeeCtrl = new wxTextCtrl(this, wxID_ANY);
    grid->Add(m_payeeCtrl, 1, wxEXPAND);

    grid->Add(new wxStaticText(this, wxID_ANY, tr("备注：", "Notes:")), 0, wxALIGN_CENTER_VERTICAL);
    m_notesCtrl = new wxTextCtrl(this, wxID_ANY);
    grid->Add(m_notesCtrl, 1, wxEXPAND);

    formBox->Add(grid, 1, wxEXPAND | wxALL, 6);
    root->Add(formBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    // 4. Footer buttons
    auto* btnRow = new wxBoxSizer(wxHORIZONTAL);
    auto* saveContinueBtn = new wxButton(this, wxID_ANY, tr("保存并再记一笔", "Save & New"));
    auto* saveBtn = new wxButton(this, wxID_OK, tr("保存记账", "Save"));
    saveBtn->SetDefault();
    auto* closeBtn = new wxButton(this, wxID_CANCEL, tr("关闭", "Close"));
    btnRow->AddStretchSpacer();
    btnRow->Add(saveContinueBtn, 0, wxRIGHT, 6);
    btnRow->Add(saveBtn, 0, wxRIGHT, 6);
    btnRow->Add(closeBtn, 0);
    root->Add(btnRow, 0, wxEXPAND | wxALL, 8);

    SetSizer(root);

    // Bind events
    m_typeChoice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { updateTransferState(); });

    parseBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        const QuickParsedEntry p = HaokeQuickParser::parseText(m_smartInput->GetValue());
        if (!p.valid) {
            wxMessageBox(tr("未在文本中识别到有效金额，请补充数字后重试。", "No valid amount detected in the input."),
                         tr("智能识别", "Smart Parser"), wxOK | wxICON_INFORMATION, this);
            return;
        }
        m_typeChoice->SetSelection(p.trxType.id() == TrxType::e_deposit ? 1 : (p.trxType.id() == TrxType::e_transfer ? 2 : 0));
        updateTransferState();
        wxDateTime dt;
        if (dt.ParseISODate(p.isoDate)) m_datePicker->SetValue(dt);
        m_amountCtrl->SetValue(formatMoney(p.amount));
        const int aIdx = findIndexOfId(m_accountIds, p.accountId);
        if (aIdx >= 0) m_accountChoice->SetSelection(aIdx);
        const int cIdx = findIndexOfId(m_categoryIds, p.categoryId);
        if (cIdx >= 0) m_categoryChoice->SetSelection(cIdx);
        m_payeeCtrl->SetValue(p.payeeName);
        m_notesCtrl->SetValue(p.notes);
    });

    saveTplBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        wxTextEntryDialog dlg(this, tr("请输入模板名称（如：工作日午餐）：", "Enter template name:"),
                              tr("保存快捷模板", "Save Quick Template"), m_payeeCtrl->GetValue());
        if (dlg.ShowModal() != wxID_OK) return;
        wxString name = dlg.GetValue();
        name.Trim(true).Trim(false);
        if (name.empty()) return;

        auto list = HaokeQuickParser::loadTemplates();
        QuickTemplate t;
        t.id = wxString::Format("tpl_%lld", static_cast<long long>(wxDateTime::Now().GetTicks()));
        t.name = name;
        const int tSel = m_typeChoice->GetSelection();
        t.trxType = (tSel == 1) ? "Deposit" : (tSel == 2 ? "Transfer" : "Withdrawal");
        m_amountCtrl->GetValue().ToDouble(&t.amount);
        const int aSel = m_accountChoice->GetSelection();
        if (aSel >= 0 && static_cast<size_t>(aSel) < m_accountIds.size()) t.accountId = m_accountIds[static_cast<size_t>(aSel)];
        const int toSel = m_toAccountChoice->GetSelection();
        if (toSel >= 0 && static_cast<size_t>(toSel) < m_accountIds.size()) t.toAccountId = m_accountIds[static_cast<size_t>(toSel)];
        const int cSel = m_categoryChoice->GetSelection();
        if (cSel >= 0 && static_cast<size_t>(cSel) < m_categoryIds.size()) t.categoryId = m_categoryIds[static_cast<size_t>(cSel)];
        t.payeeName = m_payeeCtrl->GetValue();
        t.notes = m_notesCtrl->GetValue();
        list.push_back(std::move(t));
        HaokeQuickParser::saveTemplates(list);
        rebuildTemplateButtons();
    });

    resetTplBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        auto list = HaokeQuickParser::loadTemplates();
        if (list.empty()) return;
        wxArrayString names;
        for (const auto& t : list) names.Add(wxString::Format("%s (%.2f)", t.name, t.amount));
        wxSingleChoiceDialog dlg(this, tr("选择要删除的快捷模板：", "Select template to delete:"),
                                 tr("管理模板", "Manage Templates"), names);
        if (dlg.ShowModal() == wxID_OK) {
            const int idx = dlg.GetSelection();
            if (idx >= 0 && static_cast<size_t>(idx) < list.size()) {
                list.erase(list.begin() + idx);
                HaokeQuickParser::saveTemplates(list);
                rebuildTemplateButtons();
            }
        }
    });

    saveContinueBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        saveCurrentEntry(true);
    });
    saveBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (saveCurrentEntry(false)) {
            EndModal(wxID_OK);
        }
    });
}

void HaokeQuickEntryDialog::populateChoices()
{
    const int64 defAcct = findDefaultAccountId();
    populateAccountChoice(m_accountChoice, m_accountIds, defAcct);
    std::vector<int64> dummy;
    populateAccountChoice(m_toAccountChoice, dummy, -1);
    if (m_accountIds.size() >= 2) {
        m_toAccountChoice->SetSelection(m_accountChoice->GetSelection() == 0 ? 1 : 0);
    }
    populateCategoryChoice(m_categoryChoice, m_categoryIds, -1);
}

void HaokeQuickEntryDialog::rebuildTemplateButtons()
{
    m_tplSizer->Clear(true);
    const auto list = HaokeQuickParser::loadTemplates();
    for (const auto& tpl : list) {
        wxString label = tpl.amount > 0.0
            ? wxString::Format("%s %.0f", tpl.name, tpl.amount)
            : tpl.name;
        auto* btn = new wxButton(m_tplPanel, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
        btn->Bind(wxEVT_BUTTON, [this, tpl](wxCommandEvent&) {
            if (tpl.trxType == "Deposit") m_typeChoice->SetSelection(1);
            else if (tpl.trxType == "Transfer") m_typeChoice->SetSelection(2);
            else m_typeChoice->SetSelection(0);
            updateTransferState();
            if (tpl.amount > 0.0) m_amountCtrl->SetValue(formatMoney(tpl.amount));
            const int aIdx = findIndexOfId(m_accountIds, tpl.accountId);
            if (aIdx >= 0) m_accountChoice->SetSelection(aIdx);
            const int toIdx = findIndexOfId(m_accountIds, tpl.toAccountId);
            if (toIdx >= 0) m_toAccountChoice->SetSelection(toIdx);
            const int cIdx = findIndexOfId(m_categoryIds, tpl.categoryId);
            if (cIdx >= 0) m_categoryChoice->SetSelection(cIdx);
            m_payeeCtrl->SetValue(tpl.payeeName);
            m_notesCtrl->SetValue(tpl.notes);
            m_amountCtrl->SetFocus();
        });
        m_tplSizer->Add(btn, 0, wxRIGHT, 5);
    }
    m_tplPanel->Layout();
    Layout();
}

void HaokeQuickEntryDialog::updateTransferState()
{
    const bool isTransfer = (m_typeChoice->GetSelection() == 2);
    m_toAccountChoice->Enable(isTransfer);
    m_payeeCtrl->Enable(!isTransfer);
}

bool HaokeQuickEntryDialog::saveCurrentEntry(bool keepOpen)
{
    double amount = 0.0;
    wxString amtStr = m_amountCtrl->GetValue();
    amtStr.Replace(",", "");
    if (!amtStr.ToDouble(&amount) || amount <= 0.0) {
        wxMessageBox(tr("请输入大于 0 的有效金额。", "Please enter a valid amount greater than 0."),
                     tr("极速记账", "Quick Entry"), wxOK | wxICON_WARNING, this);
        m_amountCtrl->SetFocus();
        return false;
    }

    const int aSel = m_accountChoice->GetSelection();
    if (aSel < 0 || static_cast<size_t>(aSel) >= m_accountIds.size()) {
        wxMessageBox(tr("请先新建至少一个账户。", "Please create at least one account first."),
                     tr("极速记账", "Quick Entry"), wxOK | wxICON_WARNING, this);
        return false;
    }
    const int64 acctId = m_accountIds[static_cast<size_t>(aSel)];

    const int typeSel = m_typeChoice->GetSelection();
    const TrxType trxType = (typeSel == 1) ? TrxType(TrxType::e_deposit)
                          : (typeSel == 2) ? TrxType(TrxType::e_transfer)
                                           : TrxType(TrxType::e_withdrawal);

    int64 toAcctId = -1;
    if (typeSel == 2) {
        const int toSel = m_toAccountChoice->GetSelection();
        if (toSel >= 0 && static_cast<size_t>(toSel) < m_accountIds.size()) {
            toAcctId = m_accountIds[static_cast<size_t>(toSel)];
        }
    }

    int64 catId = -1;
    const int cSel = m_categoryChoice->GetSelection();
    if (cSel >= 0 && static_cast<size_t>(cSel) < m_categoryIds.size()) {
        catId = m_categoryIds[static_cast<size_t>(cSel)];
    }

    wxString err;
    const int64 newId = createStandardTransaction(
        acctId, toAcctId, trxType, amount,
        m_datePicker->GetValue().FormatISODate(),
        wxDateTime::Now().FormatISOTime(),
        m_payeeCtrl->GetValue(), catId, wxEmptyString, m_notesCtrl->GetValue(), &err
    );
    if (newId <= 0) {
        wxMessageBox(err, tr("保存失败", "Save Failed"), wxOK | wxICON_ERROR, this);
        return false;
    }

    m_modified = true;
    if (m_bridge.onDataChanged) m_bridge.onDataChanged();

    if (keepOpen) {
        m_smartInput->Clear();
        m_amountCtrl->Clear();
        m_payeeCtrl->Clear();
        m_notesCtrl->Clear();
        m_amountCtrl->SetFocus();
        wxMessageBox(tr("已保存，可继续记下一笔。", "Saved! Ready for the next entry."),
                     tr("极速记账", "Quick Entry"), wxOK | wxICON_INFORMATION, this);
    }
    return true;
}

// =========================================================================
// Feature 1: HaokeBillImportDialog
// =========================================================================

HaokeBillImportDialog::HaokeBillImportDialog(wxWindow* parent, FrameBridge bridge)
    : wxDialog(parent, wxID_ANY, tr("微信/支付宝/银行账单智能导入", "WeChat / Alipay / Bank Bill Smart Importer"),
               wxDefaultPosition, FromDIP(wxSize(920, 620)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_bridge(std::move(bridge))
{
    SetIcon(mmPath::getProgramIcon());
    buildUi();
    populateAccountChoice(m_defaultAccountChoice, m_accountIds, findDefaultAccountId());
    CentreOnParent();
}

void HaokeBillImportDialog::buildUi()
{
    auto* root = new wxBoxSizer(wxVERTICAL);

    auto* topBar = new wxBoxSizer(wxHORIZONTAL);
    auto* chooseBtn = new wxButton(this, wxID_ANY, tr("选择账单 CSV 文件...", "Choose Bill CSV..."));
    auto* rulesBtn = new wxButton(this, wxID_ANY, tr("分类规则管理", "Classification Rules"));
    topBar->Add(chooseBtn, 0, wxRIGHT, 8);
    topBar->Add(new wxStaticText(this, wxID_ANY, tr("默认入账账户：", "Default Account:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    m_defaultAccountChoice = new wxChoice(this, wxID_ANY);
    topBar->Add(m_defaultAccountChoice, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    topBar->Add(rulesBtn, 0);
    root->Add(topBar, 0, wxEXPAND | wxALL, 8);

    m_fileStatusLabel = new wxStaticText(this, wxID_ANY,
        tr("支持微信支付、支付宝（自动识别 GBK/UTF-8 编码）及常见银行卡导出 CSV，自动跳过冗余表头与重复流水。",
           "Supports WeChat Pay, Alipay (auto GBK/UTF-8), and Bank CSV with auto header detection & deduplication."));
    root->Add(m_fileStatusLabel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    m_listCtrl = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_HRULES | wxLC_VRULES);
    m_listCtrl->EnableCheckBoxes(true);
    m_listCtrl->InsertColumn(0, tr("日期", "Date"), wxLIST_FORMAT_LEFT, FromDIP(95));
    m_listCtrl->InsertColumn(1, tr("方向", "Type"), wxLIST_FORMAT_LEFT, FromDIP(62));
    m_listCtrl->InsertColumn(2, tr("金额", "Amount"), wxLIST_FORMAT_RIGHT, FromDIP(88));
    m_listCtrl->InsertColumn(3, tr("交易对方", "Payee"), wxLIST_FORMAT_LEFT, FromDIP(165));
    m_listCtrl->InsertColumn(4, tr("智能分类", "Category"), wxLIST_FORMAT_LEFT, FromDIP(115));
    m_listCtrl->InsertColumn(5, tr("账户", "Account"), wxLIST_FORMAT_LEFT, FromDIP(115));
    m_listCtrl->InsertColumn(6, tr("去重状态", "Status"), wxLIST_FORMAT_LEFT, FromDIP(115));
    m_listCtrl->InsertColumn(7, tr("备注", "Notes"), wxLIST_FORMAT_LEFT, FromDIP(140));
    root->Add(m_listCtrl, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    m_summaryLabel = new wxStaticText(this, wxID_ANY, wxEmptyString);
    root->Add(m_summaryLabel, 0, wxEXPAND | wxALL, 8);

    auto* botBar = new wxBoxSizer(wxHORIZONTAL);
    auto* selNonDupBtn = new wxButton(this, wxID_ANY, tr("勾选全部非重复", "Select Non-Duplicates"));
    auto* uncheckAllBtn = new wxButton(this, wxID_ANY, tr("全部取消勾选", "Uncheck All"));
    auto* importBtn = new wxButton(this, wxID_ANY, tr("开始导入（先自动快照）", "Import Selected (Auto Snapshot)"));
    importBtn->SetDefault();
    auto* closeBtn = new wxButton(this, wxID_CANCEL, tr("关闭", "Close"));
    botBar->Add(selNonDupBtn, 0, wxRIGHT, 6);
    botBar->Add(uncheckAllBtn, 0, wxRIGHT, 6);
    botBar->AddStretchSpacer();
    botBar->Add(importBtn, 0, wxRIGHT, 6);
    botBar->Add(closeBtn, 0);
    root->Add(botBar, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    SetSizer(root);

    chooseBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        wxFileDialog fd(this, tr("选择微信/支付宝/银行账单 CSV", "Select Bill CSV File"),
                        wxEmptyString, wxEmptyString,
                        tr("CSV 账单文件 (*.csv;*.txt)|*.csv;*.txt|所有文件 (*.*)|*.*",
                           "CSV Bill Files (*.csv;*.txt)|*.csv;*.txt|All Files (*.*)|*.*"),
                        wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (fd.ShowModal() == wxID_OK) {
            loadCsvFile(fd.GetPath());
        }
    });

    m_defaultAccountChoice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        if (!m_currentFilePath.empty()) loadCsvFile(m_currentFilePath);
    });

    rulesBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { openRulesEditor(); });

    selNonDupBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        for (size_t i = 0; i < m_rows.size(); ++i) {
            m_rows[i].selected = !m_rows[i].duplicate;
            m_listCtrl->CheckItem(static_cast<long>(i), m_rows[i].selected);
        }
    });

    uncheckAllBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        for (size_t i = 0; i < m_rows.size(); ++i) {
            m_rows[i].selected = false;
            m_listCtrl->CheckItem(static_cast<long>(i), false);
        }
    });

    m_listCtrl->Bind(wxEVT_LIST_ITEM_CHECKED, [this](wxListEvent& evt) {
        const long idx = evt.GetIndex();
        if (idx >= 0 && static_cast<size_t>(idx) < m_rows.size()) m_rows[static_cast<size_t>(idx)].selected = true;
    });
    m_listCtrl->Bind(wxEVT_LIST_ITEM_UNCHECKED, [this](wxListEvent& evt) {
        const long idx = evt.GetIndex();
        if (idx >= 0 && static_cast<size_t>(idx) < m_rows.size()) m_rows[static_cast<size_t>(idx)].selected = false;
    });

    importBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (m_rows.empty()) {
            wxMessageBox(tr("请先选择账单 CSV 文件。", "Please select a CSV bill file first."),
                         tr("账单导入", "Bill Importer"), wxOK | wxICON_INFORMATION, this);
            return;
        }
        const int aSel = m_defaultAccountChoice->GetSelection();
        const int64 defAcct = (aSel >= 0 && static_cast<size_t>(aSel) < m_accountIds.size())
            ? m_accountIds[static_cast<size_t>(aSel)]
            : findDefaultAccountId();
        const BillImportSummary sum = HaokeBillImporter::commitImport(m_bridge.db, m_bridge.dbPath, m_rows, defAcct);
        if (sum.importedCount > 0) {
            m_modified = true;
            if (m_bridge.onDataChanged) m_bridge.onDataChanged();
        }
        wxString msg = wxString::Format(
            tr("导入完成！\n成功导入：%d 条\n跳过：%d 条\n失败：%d 条",
               "Import complete!\nImported: %d\nSkipped: %d\nFailed: %d"),
            sum.importedCount, sum.skippedCount, sum.failedCount
        );
        if (!sum.snapshotPath.empty()) {
            msg += "\n" + tr("导入前已自动创建快照，可随时在「本地快照回滚」恢复。",
                             "Auto safety snapshot created before import (restorable via Snapshot Manager).");
        }
        if (!sum.error.empty()) {
            msg += "\n" + sum.error;
        }
        wxMessageBox(msg, tr("账单导入结果", "Bill Import Summary"), wxOK | wxICON_INFORMATION, this);
        if (sum.importedCount > 0) {
            loadCsvFile(m_currentFilePath); // Refresh duplicate markers
        }
    });
}

void HaokeBillImportDialog::loadCsvFile(const wxString& path)
{
    m_currentFilePath = path;
    const int aSel = m_defaultAccountChoice->GetSelection();
    const int64 defAcct = (aSel >= 0 && static_cast<size_t>(aSel) < m_accountIds.size())
        ? m_accountIds[static_cast<size_t>(aSel)]
        : findDefaultAccountId();

    const auto rules = loadImportRules();
    BillParseResult parsed = HaokeBillImporter::parseFile(path, defAcct, rules);
    if (!parsed.error.empty()) {
        wxMessageBox(parsed.error, tr("解析失败", "Parse Failed"), wxOK | wxICON_ERROR, this);
        return;
    }

    m_rows = std::move(parsed.rows);
    m_fileStatusLabel->SetLabel(wxString::Format(
        tr("已识别：%s | 编码：%s | 有效流水：%zu 条 | 自动过滤不计收支：%d 条 | 检测重复：%d 条",
           "Detected: %s | Encoding: %s | Parsed: %zu | Skipped Neutral: %d | Duplicates: %d"),
        HaokeBillImporter::formatDisplayName(parsed.format),
        parsed.detectedEncoding,
        m_rows.size(),
        parsed.skippedNeutral,
        parsed.duplicateCount
    ));
    refreshList();
}

void HaokeBillImportDialog::refreshList()
{
    m_listCtrl->Freeze();
    m_listCtrl->DeleteAllItems();
    int readyCount = 0;
    double readyExp = 0.0, readyInc = 0.0;

    for (size_t i = 0; i < m_rows.size(); ++i) {
        const auto& r = m_rows[i];
        const long idx = m_listCtrl->InsertItem(static_cast<long>(i), r.isoDate);
        m_listCtrl->SetItem(idx, 1, r.trxType.id() == TrxType::e_deposit ? tr("收入", "Income") : tr("支出", "Expense"));
        m_listCtrl->SetItem(idx, 2, formatMoney(r.amount));
        m_listCtrl->SetItem(idx, 3, r.payee);
        m_listCtrl->SetItem(idx, 4, r.categoryName.empty() ? tr("（未匹配）", "(None)") : r.categoryName);
        m_listCtrl->SetItem(idx, 5, r.accountName);
        m_listCtrl->SetItem(idx, 6, r.duplicate ? r.duplicateReason : tr("待导入", "Ready"));
        m_listCtrl->SetItem(idx, 7, r.notes);
        m_listCtrl->CheckItem(idx, r.selected);
        if (r.duplicate) {
            m_listCtrl->SetItemTextColour(idx, wxColour(150, 150, 150));
        }
        else if (r.selected) {
            readyCount++;
            if (r.trxType.id() == TrxType::e_deposit) readyInc += r.amount;
            else readyExp += r.amount;
        }
    }
    m_listCtrl->Thaw();
    m_summaryLabel->SetLabel(wxString::Format(
        tr("待导入：%d 条（支出 %.2f / 收入 %.2f）", "Selected: %d rows (Expense %.2f / Income %.2f)"),
        readyCount, readyExp, readyInc
    ));
}

void HaokeBillImportDialog::openRulesEditor()
{
    wxDialog dlg(this, wxID_ANY, tr("关键词自动分类规则（三端共享）", "Auto-Classification Rules (Cross-Platform)"),
                 wxDefaultPosition, FromDIP(wxSize(680, 440)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    auto* sz = new wxBoxSizer(wxVERTICAL);
    auto* lc = new wxListCtrl(&dlg, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL);
    lc->InsertColumn(0, tr("关键词（用 | 分隔）", "Keywords (| separated)"), wxLIST_FORMAT_LEFT, FromDIP(280));
    lc->InsertColumn(1, tr("目标分类", "Category"), wxLIST_FORMAT_LEFT, FromDIP(140));
    lc->InsertColumn(2, tr("方向限定", "Type"), wxLIST_FORMAT_LEFT, FromDIP(95));
    lc->InsertColumn(3, tr("账户提示", "Account Hint"), wxLIST_FORMAT_LEFT, FromDIP(120));
    sz->Add(lc, 1, wxEXPAND | wxALL, 8);

    std::vector<ImportRule> rules = loadImportRules();
    auto reloadLc = [&]() {
        lc->DeleteAllItems();
        for (size_t i = 0; i < rules.size(); ++i) {
            const long row = lc->InsertItem(static_cast<long>(i), rules[i].keyword);
            lc->SetItem(row, 1, rules[i].categoryName);
            lc->SetItem(row, 2, rules[i].trxType.empty() ? tr("全部", "Any") : rules[i].trxType);
            lc->SetItem(row, 3, rules[i].accountHint);
        }
    };
    reloadLc();

    auto* bar = new wxBoxSizer(wxHORIZONTAL);
    auto* addBtn = new wxButton(&dlg, wxID_ANY, tr("新增规则", "Add Rule"));
    auto* delBtn = new wxButton(&dlg, wxID_ANY, tr("删除选中", "Delete Selected"));
    auto* okBtn = new wxButton(&dlg, wxID_OK, tr("保存并重新识别", "Save & Re-Apply"));
    bar->Add(addBtn, 0, wxRIGHT, 6);
    bar->Add(delBtn, 0, wxRIGHT, 6);
    bar->AddStretchSpacer();
    bar->Add(okBtn, 0);
    sz->Add(bar, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    dlg.SetSizer(sz);

    addBtn->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
        wxTextEntryDialog kwDlg(&dlg, tr("输入匹配关键词（多个用 | 分隔，如：瑞幸|星巴克）：", "Enter keywords (separate with |):"),
                                tr("新增规则", "Add Rule"));
        if (kwDlg.ShowModal() != wxID_OK || kwDlg.GetValue().Trim().empty()) return;
        wxTextEntryDialog catDlg(&dlg, tr("输入归属分类名（如：餐饮）：", "Enter target category name:"),
                                 tr("新增规则", "Add Rule"));
        if (catDlg.ShowModal() != wxID_OK || catDlg.GetValue().Trim().empty()) return;
        ImportRule r;
        r.keyword = kwDlg.GetValue().Trim(true).Trim(false);
        r.categoryName = catDlg.GetValue().Trim(true).Trim(false);
        r.enabled = true;
        rules.insert(rules.begin(), std::move(r));
        reloadLc();
    });
    delBtn->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
        const long sel = lc->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
        if (sel >= 0 && static_cast<size_t>(sel) < rules.size()) {
            rules.erase(rules.begin() + sel);
            reloadLc();
        }
    });

    if (dlg.ShowModal() == wxID_OK) {
        saveImportRules(rules);
        if (!m_currentFilePath.empty()) {
            loadCsvFile(m_currentFilePath);
        }
    }
}

// =========================================================================
// Feature 2: HaokeLanSyncDialog
// =========================================================================

HaokeLanSyncDialog::HaokeLanSyncDialog(wxWindow* parent, FrameBridge bridge)
    : wxDialog(parent, wxID_ANY, tr("局域网直连同步（零云端）", "LAN Direct Sync (Zero Cloud)"),
               wxDefaultPosition, FromDIP(wxSize(760, 500)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_bridge(std::move(bridge))
{
    SetIcon(mmPath::getProgramIcon());
    buildUi();
    startServerAndRenderQr();
    CentreOnParent();
}

HaokeLanSyncDialog::~HaokeLanSyncDialog()
{
    m_server.stop();
}

void HaokeLanSyncDialog::buildUi()
{
    auto* root = new wxBoxSizer(wxVERTICAL);
    auto* body = new wxBoxSizer(wxHORIZONTAL);

    // Left: QR + Connection Info
    auto* leftBox = new wxStaticBoxSizer(wxVERTICAL, this, tr("配对二维码与临时配对码", "Pairing QR & One-Time PIN"));
    m_qrBitmap = new wxStaticBitmap(this, wxID_ANY, wxBitmap(220, 220));
    leftBox->Add(m_qrBitmap, 0, wxALIGN_CENTER | wxALL, 8);

    m_endpointLabel = new wxStaticText(this, wxID_ANY, wxEmptyString);
    leftBox->Add(m_endpointLabel, 0, wxLEFT | wxRIGHT | wxBOTTOM, 6);

    m_pinLabel = new wxStaticText(this, wxID_ANY, wxEmptyString);
    wxFont pinFont = m_pinLabel->GetFont();
    pinFont.MakeBold();
    pinFont.SetPointSize(pinFont.GetPointSize() + 4);
    m_pinLabel->SetFont(pinFont);
    leftBox->Add(m_pinLabel, 0, wxLEFT | wxRIGHT | wxBOTTOM, 6);

    m_pairUriCtrl = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    leftBox->Add(m_pairUriCtrl, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    auto* leftBtns = new wxBoxSizer(wxHORIZONTAL);
    auto* copyBtn = new wxButton(this, wxID_ANY, tr("复制配对链接", "Copy Pair URI"));
    auto* regenBtn = new wxButton(this, wxID_ANY, tr("刷新配对码", "New PIN"));
    leftBtns->Add(copyBtn, 1, wxRIGHT, 4);
    leftBtns->Add(regenBtn, 1);
    leftBox->Add(leftBtns, 0, wxEXPAND | wxALL, 6);
    body->Add(leftBox, 0, wxEXPAND | wxALL, 8);

    // Right: Instructions + Live Log
    auto* rightBox = new wxStaticBoxSizer(wxVERTICAL, this, tr("使用步骤与同步日志", "Instructions & Sync Log"));
    auto* helpText = new wxStaticText(this, wxID_ANY, tr(
        "1. 确保手机与当前电脑连接在同一局域网 Wi-Fi 下。\n"
        "2. 在安卓端侧边栏打开「浩科扩展中心 → 局域网直连同步」。\n"
        "3. 安卓端会自动发现本机（或手动输入左侧 IP / 端口 / 6 位配对码）。\n"
        "4. 支持三种安全同步方式：\n"
        "   • 拉取到手机：下载电脑端完整账本（带 SHA-256 校验）\n"
        "   • 推送覆盖电脑：电脑端自动先做快照后再覆盖并热重载\n"
        "   • 智能增量合并：把手机端新增交易自动去重并入当前电脑账本\n"
        "5. 关闭本窗口即自动停止局域网服务，全程零云端中转。",
        "1. Connect your phone and computer to the same local Wi-Fi.\n"
        "2. Open Android Drawer -> Haoke Toolbox -> LAN Direct Sync.\n"
        "3. Auto-discover this PC or enter the IP, port & 6-digit PIN.\n"
        "4. Three safe sync modes:\n"
        "   • Pull to Phone (SHA-256 verified snapshot)\n"
        "   • Push to PC (auto safety snapshot before replace)\n"
        "   • Smart Merge (deduplicated merge into current PC DB)\n"
        "5. Closing this dialog immediately stops the local LAN service."
    ));
    helpText->Wrap(FromDIP(380));
    rightBox->Add(helpText, 0, wxALL, 6);

    m_logCtrl = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                               wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
    rightBox->Add(m_logCtrl, 1, wxEXPAND | wxALL, 6);
    body->Add(rightBox, 1, wxEXPAND | wxTOP | wxRIGHT | wxBOTTOM, 8);

    root->Add(body, 1, wxEXPAND);

    auto* bot = new wxBoxSizer(wxHORIZONTAL);
    bot->AddStretchSpacer();
    bot->Add(new wxButton(this, wxID_CANCEL, tr("停止服务并关闭", "Stop Server & Close")), 0, wxALL, 8);
    root->Add(bot, 0, wxEXPAND);

    SetSizer(root);

    copyBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(m_pairUriCtrl->GetValue()));
            wxTheClipboard->Close();
            appendLog(tr("已复制配对链接到剪贴板。", "Pairing URI copied to clipboard."));
        }
    });
    regenBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        startServerAndRenderQr();
    });
}

void HaokeLanSyncDialog::startServerAndRenderQr()
{
    LanSyncCallbacks cbs;
    cbs.exportSnapshot = [this](wxString& outTempFile, wxString& outDbName, int64& outTrxCount, bool& outEncrypted, wxString& outErr) -> bool {
        outDbName = wxFileName(m_bridge.dbPath).GetFullName();
        outEncrypted = (m_bridge.db && m_bridge.db->IsEncrypted());
        outTempFile = wxFileName::CreateTempFileName("haoke_sync_out_") + ".mmb";
        outTrxCount = 0;
        if (m_bridge.db && m_bridge.db->IsOpen()) {
            try {
                wxSQLite3ResultSet rs = m_bridge.db->ExecuteQuery(
                    "SELECT COUNT(*) FROM CHECKINGACCOUNT_V1 WHERE DELETEDTIME IS NULL OR DELETEDTIME = '';"
                );
                if (rs.NextRow()) outTrxCount = rs.GetInt64(0);
                rs.Finalize();
            }
            catch (...) {}

            if (!outEncrypted) {
                try {
                    wxRemoveFile(outTempFile);
                    m_bridge.db->ExecuteUpdate(wxString::Format("VACUUM INTO '%s';", escapeSqlLiteral(outTempFile)));
                    if (wxFileExists(outTempFile)) return true;
                }
                catch (...) {}
            }
            try {
                m_bridge.db->ExecuteUpdate("PRAGMA wal_checkpoint(TRUNCATE);");
            }
            catch (...) {}
        }
        if (!wxCopyFile(m_bridge.dbPath, outTempFile, true)) {
            outErr = tr("导出当前账本失败。", "Failed to export current database.");
            return false;
        }
        return true;
    };

    cbs.replaceDatabase = [this](const wxString& incomingFile, wxString& outErr) -> bool {
        if (!m_bridge.onReplaceDatabase) {
            outErr = tr("桌面端未配置账本重载回调。", "Database replace callback unavailable.");
            return false;
        }
        return m_bridge.onReplaceDatabase(
            incomingFile,
            tr("局域网同步覆盖前自动快照", "Auto snapshot before LAN sync replace"),
            outErr
        );
    };

    cbs.mergeDatabase = [this](const wxString& incomingFile, int& outMerged, int& outSkipped, wxString& outErr) -> bool {
        const MergeStats st = HaokeLanSyncServer::mergeExternalDatabaseIntoCurrent(
            m_bridge.db, m_bridge.dbPath, incomingFile
        );
        outMerged = st.mergedTransactions;
        outSkipped = st.skippedDuplicates;
        outErr = st.error;
        if (st.ok && st.mergedTransactions > 0 && m_bridge.onDataChanged) {
            m_bridge.onDataChanged();
        }
        return st.ok;
    };

    cbs.onLog = [this](const wxString& line) {
        appendLog(line);
    };

    wxString err;
    const wxString dbName = wxFileName(m_bridge.dbPath).GetFullName();
    if (!m_server.start(dbName, HaokeLanSyncServer::kDefaultHttpPort, std::move(cbs), &err)) {
        appendLog(tr("启动局域网同步失败：", "Failed to start LAN sync server: ") + err);
        wxMessageBox(err, tr("局域网同步", "LAN Sync"), wxOK | wxICON_ERROR, this);
        return;
    }

    const wxString uri = m_server.getPairUri();
    m_endpointLabel->SetLabel(wxString::Format("IP: %s   Port: %u", m_server.getHostIp(), static_cast<unsigned>(m_server.getPort())));
    m_pinLabel->SetLabel(wxString::Format(tr("6 位配对码：%s", "6-Digit PIN: %s"), m_server.getPin()));
    m_pairUriCtrl->SetValue(uri);

    HaokeQrCode qr;
    if (qr.encode(std::string(uri.utf8_str().data()))) {
        const int targetPx = FromDIP(220);
        const int scale = std::max(3, targetPx / (qr.size() + 8));
        m_qrBitmap->SetBitmap(qr.toBitmap(scale, 4));
    }
    appendLog(wxString::Format(
        tr("服务已就绪：http://%s:%u （UDP 自动发现端口 %u，配对码 %s）",
           "Server ready at http://%s:%u (UDP discovery %u, PIN %s)"),
        m_server.getHostIp(),
        static_cast<unsigned>(m_server.getPort()),
        static_cast<unsigned>(HaokeLanSyncServer::kDiscoveryUdpPort),
        m_server.getPin()
    ));
    Layout();
}

void HaokeLanSyncDialog::appendLog(const wxString& line)
{
    if (!m_logCtrl) return;
    m_logCtrl->AppendText("[" + wxDateTime::Now().FormatISOTime() + "] " + line + "\n");
}

// =========================================================================
// Feature 6: HaokeHealthDashboardDialog
// =========================================================================

HaokeHealthDashboardDialog::HaokeHealthDashboardDialog(wxWindow* parent)
    : wxDialog(parent, wxID_ANY, tr("月度财务健康体检与预算预警", "Monthly Financial Health & Budget Alerts"),
               wxDefaultPosition, FromDIP(wxSize(860, 620)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
{
    SetIcon(mmPath::getProgramIcon());
    buildUi();
    refreshReport();
    CentreOnParent();
}

void HaokeHealthDashboardDialog::buildUi()
{
    auto* root = new wxBoxSizer(wxVERTICAL);

    // Month Picker bar
    auto* topBar = new wxBoxSizer(wxHORIZONTAL);
    const wxDateTime today = wxDateTime::Today();
    topBar->Add(new wxStaticText(this, wxID_ANY, tr("统计月份：", "Month:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_yearSpin = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, FromDIP(wxSize(80, -1)), wxSP_ARROW_KEYS, 1990, 2099, today.GetYear());
    m_monthChoice = new wxChoice(this, wxID_ANY);
    for (int m = 1; m <= 12; ++m) m_monthChoice->Append(wxString::Format("%02d", m));
    m_monthChoice->SetSelection(static_cast<int>(today.GetMonth()));
    auto* thisMonthBtn = new wxButton(this, wxID_ANY, tr("回到本月", "This Month"));
    topBar->Add(m_yearSpin, 0, wxRIGHT, 6);
    topBar->Add(m_monthChoice, 0, wxRIGHT, 8);
    topBar->Add(thisMonthBtn, 0);
    root->Add(topBar, 0, wxEXPAND | wxALL, 8);

    // KPI Cards grid
    auto* kpiBox = new wxStaticBoxSizer(wxVERTICAL, this, tr("核心健康指标", "Key Health Metrics"));
    auto* kpiGrid = new wxGridSizer(2, 3, 8, 12);
    auto makeKpi = [&](const wxString& title, wxStaticText*& outVal) {
        auto* p = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_SIMPLE);
        auto* s = new wxBoxSizer(wxVERTICAL);
        s->Add(new wxStaticText(p, wxID_ANY, title), 0, wxLEFT | wxTOP | wxRIGHT, 8);
        outVal = new wxStaticText(p, wxID_ANY, "0.00");
        wxFont f = outVal->GetFont();
        f.MakeBold();
        f.SetPointSize(f.GetPointSize() + 3);
        outVal->SetFont(f);
        s->Add(outVal, 0, wxALL, 8);
        p->SetSizer(s);
        kpiGrid->Add(p, 1, wxEXPAND);
    };
    makeKpi(tr("本月收入", "Monthly Income"), m_incomeVal);
    makeKpi(tr("本月总支出", "Monthly Expense"), m_expenseVal);
    makeKpi(tr("净结余 / 储蓄率", "Net Savings / Rate"), m_savingsVal);
    makeKpi(tr("支出环比变化", "MoM Expense Change"), m_momVal);
    makeKpi(tr("剩余日均安全可用额度", "Daily Safe Spend Left"), m_dailySafeVal);
    makeKpi(tr("剔除待报销后真实支出", "Real Spend (Excl. Reimburse)"), m_realSpendVal);
    kpiBox->Add(kpiGrid, 0, wxEXPAND | wxALL, 4);

    // Overall budget progress bar
    auto* barRow = new wxBoxSizer(wxHORIZONTAL);
    m_budgetGauge = new wxGauge(this, wxID_ANY, 100, wxDefaultPosition, FromDIP(wxSize(-1, 20)));
    m_budgetStatusLabel = new wxStaticText(this, wxID_ANY, wxEmptyString);
    barRow->Add(m_budgetGauge, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    barRow->Add(m_budgetStatusLabel, 0, wxALIGN_CENTER_VERTICAL);
    kpiBox->Add(barRow, 0, wxEXPAND | wxALL, 6);
    root->Add(kpiBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    // Lower split: Budget Alerts & Top Categories
    auto* listsRow = new wxBoxSizer(wxHORIZONTAL);

    auto* bBox = new wxStaticBoxSizer(wxVERTICAL, this, tr("分类预算预警（绿<75% / 橙75-99% / 红>=100%）", "Category Budget Alerts"));
    m_budgetList = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_HRULES);
    m_budgetList->InsertColumn(0, tr("分类", "Category"), wxLIST_FORMAT_LEFT, FromDIP(145));
    m_budgetList->InsertColumn(1, tr("已花/预算", "Spent / Budget"), wxLIST_FORMAT_RIGHT, FromDIP(130));
    m_budgetList->InsertColumn(2, tr("使用率", "Used %"), wxLIST_FORMAT_RIGHT, FromDIP(75));
    m_budgetList->InsertColumn(3, tr("状态", "Alert"), wxLIST_FORMAT_LEFT, FromDIP(80));
    bBox->Add(m_budgetList, 1, wxEXPAND | wxALL, 4);
    listsRow->Add(bBox, 3, wxEXPAND | wxRIGHT, 6);

    auto* tBox = new wxStaticBoxSizer(wxVERTICAL, this, tr("支出 TOP 分类排行", "Top Spending Categories"));
    m_topCatList = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_HRULES);
    m_topCatList->InsertColumn(0, tr("分类", "Category"), wxLIST_FORMAT_LEFT, FromDIP(150));
    m_topCatList->InsertColumn(1, tr("金额", "Amount"), wxLIST_FORMAT_RIGHT, FromDIP(95));
    m_topCatList->InsertColumn(2, tr("占比", "Share"), wxLIST_FORMAT_RIGHT, FromDIP(65));
    tBox->Add(m_topCatList, 1, wxEXPAND | wxALL, 4);
    listsRow->Add(tBox, 2, wxEXPAND);

    root->Add(listsRow, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    auto* bot = new wxBoxSizer(wxHORIZONTAL);
    bot->AddStretchSpacer();
    bot->Add(new wxButton(this, wxID_CANCEL, tr("关闭", "Close")), 0, wxALL, 8);
    root->Add(bot, 0, wxEXPAND);
    SetSizer(root);

    m_yearSpin->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) { refreshReport(); });
    m_monthChoice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { refreshReport(); });
    thisMonthBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        const wxDateTime now = wxDateTime::Today();
        m_yearSpin->SetValue(now.GetYear());
        m_monthChoice->SetSelection(static_cast<int>(now.GetMonth()));
        refreshReport();
    });
}

void HaokeHealthDashboardDialog::refreshReport()
{
    const MonthlyHealthReport rep = FinanceHealthAnalyzer::analyzeMonth(
        m_yearSpin->GetValue(), m_monthChoice->GetSelection() + 1
    );

    m_incomeVal->SetLabel(formatMoney(rep.income));
    m_expenseVal->SetLabel(formatMoney(rep.expense));
    m_savingsVal->SetLabel(wxString::Format("%.2f (%.1f%%)", rep.netSavings, rep.savingsRatePct));
    m_savingsVal->SetForegroundColour(rep.netSavings >= 0.0 ? wxColour(22, 163, 74) : wxColour(225, 77, 90));

    if (rep.prevMonthExpense > 0.0) {
        m_momVal->SetLabel(wxString::Format("%+.1f%%", rep.momExpenseDeltaPct));
        m_momVal->SetForegroundColour(rep.momExpenseDeltaPct <= 0.0 ? wxColour(22, 163, 74) : wxColour(200, 110, 0));
    }
    else {
        m_momVal->SetLabel(tr("无上月数据", "No Prev Month"));
    }

    if (rep.totalBudget > 0.0) {
        m_dailySafeVal->SetLabel(wxString::Format(tr("%.2f/天 (余%d天)", "%.2f/day (%dd left)"), rep.dailySafeSpend, rep.remainingDaysInMonth));
        m_budgetGauge->SetValue(std::clamp(static_cast<int>(std::round(rep.totalBudgetUsedPct)), 0, 100));
        wxString statusTxt = wxString::Format(tr("总预算 %.2f / %.2f (%.1f%%)", "Budget %.2f / %.2f (%.1f%%)"),
                                              rep.expense, rep.totalBudget, rep.totalBudgetUsedPct);
        if (rep.overallBudgetLevel == BudgetAlertLevel::Exceeded) {
            m_budgetStatusLabel->SetForegroundColour(wxColour(225, 77, 90));
            statusTxt += tr(" [已超支]", " [EXCEEDED]");
        }
        else if (rep.overallBudgetLevel == BudgetAlertLevel::Warning) {
            m_budgetStatusLabel->SetForegroundColour(wxColour(210, 120, 0));
            statusTxt += tr(" [预警]", " [WARNING]");
        }
        else {
            m_budgetStatusLabel->SetForegroundColour(wxColour(22, 163, 74));
            statusTxt += tr(" [健康]", " [SAFE]");
        }
        m_budgetStatusLabel->SetLabel(statusTxt);
    }
    else {
        m_dailySafeVal->SetLabel(tr("未设置本月预算", "No Budget Set"));
        m_budgetGauge->SetValue(0);
        m_budgetStatusLabel->SetLabel(tr("提示：在预算模块配置本月或本年预算后自动开启预警", "Tip: Configure a budget to enable alerts"));
    }

    m_realSpendVal->SetLabel(wxString::Format("%.2f (-%.2f)", rep.adjustedRealExpense, rep.pendingReimburseAmount));

    m_budgetList->DeleteAllItems();
    for (size_t i = 0; i < rep.budgetItems.size(); ++i) {
        const auto& b = rep.budgetItems[i];
        const long idx = m_budgetList->InsertItem(static_cast<long>(i), b.categoryName);
        m_budgetList->SetItem(idx, 1, wxString::Format("%.2f / %.2f", b.actualSpent, b.budgetAmount));
        m_budgetList->SetItem(idx, 2, wxString::Format("%.1f%%", b.usedPct));
        if (b.level == BudgetAlertLevel::Exceeded) {
            m_budgetList->SetItem(idx, 3, tr("红灯超支", "Exceeded"));
            m_budgetList->SetItemTextColour(idx, wxColour(225, 77, 90));
        }
        else if (b.level == BudgetAlertLevel::Warning) {
            m_budgetList->SetItem(idx, 3, tr("橙灯预警", "Warning"));
            m_budgetList->SetItemTextColour(idx, wxColour(205, 115, 0));
        }
        else {
            m_budgetList->SetItem(idx, 3, tr("绿灯安全", "Safe"));
            m_budgetList->SetItemTextColour(idx, wxColour(22, 163, 74));
        }
    }

    m_topCatList->DeleteAllItems();
    for (size_t i = 0; i < rep.topCategories.size(); ++i) {
        const auto& c = rep.topCategories[i];
        const long idx = m_topCatList->InsertItem(static_cast<long>(i), c.categoryName);
        m_topCatList->SetItem(idx, 1, formatMoney(c.amount));
        m_topCatList->SetItem(idx, 2, wxString::Format("%.1f%%", c.sharePct));
    }
    Layout();
}

// =========================================================================
// Feature 5: HaokeCreditCardDialog
// =========================================================================

HaokeCreditCardDialog::HaokeCreditCardDialog(wxWindow* parent, FrameBridge bridge)
    : wxDialog(parent, wxID_ANY, tr("信用卡账单日、免息期与一键还款中心", "Credit Card Billing, Interest-Free & Repay Center"),
               wxDefaultPosition, FromDIP(wxSize(880, 500)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_bridge(std::move(bridge))
{
    SetIcon(mmPath::getProgramIcon());
    buildUi();
    refreshCards();
    CentreOnParent();
}

void HaokeCreditCardDialog::buildUi()
{
    auto* root = new wxBoxSizer(wxVERTICAL);

    m_bestBanner = new wxStaticText(this, wxID_ANY, wxEmptyString);
    wxFont bf = m_bestBanner->GetFont();
    bf.MakeBold();
    m_bestBanner->SetFont(bf);
    m_bestBanner->SetForegroundColour(wxColour(22, 163, 74));
    root->Add(m_bestBanner, 0, wxEXPAND | wxALL, 10);

    m_listCtrl = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_HRULES);
    m_listCtrl->InsertColumn(0, tr("信用卡账户", "Card Account"), wxLIST_FORMAT_LEFT, FromDIP(145));
    m_listCtrl->InsertColumn(1, tr("当前欠款", "Debt"), wxLIST_FORMAT_RIGHT, FromDIP(90));
    m_listCtrl->InsertColumn(2, tr("已出账单", "Billed"), wxLIST_FORMAT_RIGHT, FromDIP(85));
    m_listCtrl->InsertColumn(3, tr("未出账单", "Unbilled"), wxLIST_FORMAT_RIGHT, FromDIP(85));
    m_listCtrl->InsertColumn(4, tr("额度使用率", "Util %"), wxLIST_FORMAT_RIGHT, FromDIP(80));
    m_listCtrl->InsertColumn(5, tr("账单/还款日", "Bill/Due Day"), wxLIST_FORMAT_CENTER, FromDIP(95));
    m_listCtrl->InsertColumn(6, tr("下期还款倒计时", "Next Due"), wxLIST_FORMAT_LEFT, FromDIP(130));
    m_listCtrl->InsertColumn(7, tr("今日刷卡免息", "Free Days Today"), wxLIST_FORMAT_RIGHT, FromDIP(115));
    root->Add(m_listCtrl, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    auto* bar = new wxBoxSizer(wxHORIZONTAL);
    auto* addBtn = new wxButton(this, wxID_ANY, tr("绑定/新增信用卡配置", "Configure Card"));
    auto* editBtn = new wxButton(this, wxID_ANY, tr("修改选中卡片", "Edit Selected"));
    auto* repayBtn = new wxButton(this, wxID_ANY, tr("一键还款（生成标准转账）", "One-Click Repay"));
    repayBtn->SetDefault();
    auto* closeBtn = new wxButton(this, wxID_CANCEL, tr("关闭", "Close"));
    bar->Add(addBtn, 0, wxRIGHT, 6);
    bar->Add(editBtn, 0, wxRIGHT, 6);
    bar->Add(repayBtn, 0, wxRIGHT, 6);
    bar->AddStretchSpacer();
    bar->Add(closeBtn, 0);
    root->Add(bar, 0, wxEXPAND | wxALL, 8);
    SetSizer(root);

    addBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { editOrAddCardConfig(false); });
    editBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { editOrAddCardConfig(true); });
    repayBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { repaySelectedCard(); });
}

void HaokeCreditCardDialog::refreshCards()
{
    m_listCtrl->DeleteAllItems();
    m_listedAccountIds.clear();
    const auto summaries = CreditCardManager::computeSummaries();
    if (summaries.empty()) {
        m_bestBanner->SetLabel(tr("尚未配置信用卡账单日，请点击下方「绑定/新增信用卡配置」选择信用卡账户。",
                                  "No credit card configured yet. Click 'Configure Card' below to bind a card account."));
        return;
    }

    for (size_t i = 0; i < summaries.size(); ++i) {
        const auto& s = summaries[i];
        m_listedAccountIds.push_back(s.config.accountId);
        const long idx = m_listCtrl->InsertItem(static_cast<long>(i), s.accountName);
        m_listCtrl->SetItem(idx, 1, formatMoney(s.currentDebt));
        m_listCtrl->SetItem(idx, 2, formatMoney(s.billedAmount));
        m_listCtrl->SetItem(idx, 3, formatMoney(s.unbilledAmount));
        m_listCtrl->SetItem(idx, 4, s.config.creditLimit > 0.0 ? wxString::Format("%.1f%%", s.utilizationPct) : wxString("-"));
        m_listCtrl->SetItem(idx, 5, wxString::Format("%d / %d", s.config.billDay, s.config.dueDay));
        m_listCtrl->SetItem(idx, 6, wxString::Format(tr("%s (余%d天)", "%s (%dd)"), s.nextDueDateIso, s.daysUntilDue));
        wxString freeStr = wxString::Format(tr("%d 天", "%d d"), s.interestFreeDaysToday);
        if (s.isBestCardToday) {
            freeStr += tr(" ★推荐", " ★Best");
            m_bestBanner->SetLabel(wxString::Format(
                tr("今日刷卡最长免息推荐：%s（免息期 %d 天，下期还款日 %s）",
                   "Best Card Today: %s (%d interest-free days, next due %s)"),
                s.accountName, s.interestFreeDaysToday, s.nextDueDateIso
            ));
        }
        m_listCtrl->SetItem(idx, 7, freeStr);
        if (s.daysUntilDue <= 3 && s.currentDebt > 0.0) {
            m_listCtrl->SetItemTextColour(idx, wxColour(225, 77, 90));
        }
    }
}

void HaokeCreditCardDialog::editOrAddCardConfig(bool editSelected)
{
    auto configs = CreditCardManager::loadConfigs();
    CreditCardConfig current;
    if (editSelected) {
        const long sel = m_listCtrl->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
        if (sel < 0 || static_cast<size_t>(sel) >= m_listedAccountIds.size()) {
            wxMessageBox(tr("请先选择一张信用卡。", "Please select a card first."),
                         tr("信用卡配置", "Card Config"), wxOK | wxICON_INFORMATION, this);
            return;
        }
        const int64 targetId = m_listedAccountIds[static_cast<size_t>(sel)];
        for (const auto& c : configs) {
            if (c.accountId == targetId) { current = c; break; }
        }
    }

    wxDialog dlg(this, wxID_ANY, tr("信用卡账单日与额度配置", "Credit Card Billing Configuration"),
                 wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
    auto* sz = new wxBoxSizer(wxVERTICAL);
    auto* grid = new wxFlexGridSizer(2, 6, 10);

    std::vector<int64> acctIds;
    auto* acctChoice = new wxChoice(&dlg, wxID_ANY);
    populateAccountChoice(acctChoice, acctIds, current.accountId);
    if (acctIds.empty()) {
        wxMessageBox(tr("当前没有可用账户。", "No open accounts available."), tr("提示", "Info"), wxOK | wxICON_WARNING, this);
        return;
    }

    auto* billSpin = new wxSpinCtrl(&dlg, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 1, 28, current.billDay);
    auto* dueSpin = new wxSpinCtrl(&dlg, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 1, 28, current.dueDay);
    auto* limitCtrl = new wxTextCtrl(&dlg, wxID_ANY, formatMoney(current.creditLimit > 0.0 ? current.creditLimit : 20000.0));
    std::vector<int64> repayIds;
    auto* repayChoice = new wxChoice(&dlg, wxID_ANY);
    populateAccountChoice(repayChoice, repayIds, current.defaultRepayAccountId);

    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("信用卡账户：", "Card Account:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(acctChoice, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("每月账单日 (1-28)：", "Statement Day (1-28):")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(billSpin, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("每月还款日 (1-28)：", "Due Day (1-28):")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(dueSpin, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("授信额度：", "Credit Limit:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(limitCtrl, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("默认还款借记卡：", "Default Repay Account:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(repayChoice, 1, wxEXPAND);

    sz->Add(grid, 1, wxEXPAND | wxALL, 12);
    sz->Add(dlg.CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
    dlg.SetSizerAndFit(sz);
    dlg.CentreOnParent();

    if (dlg.ShowModal() != wxID_OK) return;

    CreditCardConfig updated;
    updated.accountId = acctIds[static_cast<size_t>(acctChoice->GetSelection())];
    updated.billDay = billSpin->GetValue();
    updated.dueDay = dueSpin->GetValue();
    limitCtrl->GetValue().ToDouble(&updated.creditLimit);
    updated.defaultRepayAccountId = repayIds[static_cast<size_t>(repayChoice->GetSelection())];

    bool replaced = false;
    for (auto& c : configs) {
        if (c.accountId == updated.accountId) {
            c = updated;
            replaced = true;
            break;
        }
    }
    if (!replaced) configs.push_back(updated);
    CreditCardManager::saveConfigs(configs);
    refreshCards();
}

void HaokeCreditCardDialog::repaySelectedCard()
{
    const long sel = m_listCtrl->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= m_listedAccountIds.size()) {
        wxMessageBox(tr("请先选择要还款的信用卡。", "Please select a card to repay."),
                     tr("一键还款", "One-Click Repay"), wxOK | wxICON_INFORMATION, this);
        return;
    }

    const auto summaries = CreditCardManager::computeSummaries();
    const int64 cardId = m_listedAccountIds[static_cast<size_t>(sel)];
    const CreditCardSummary* target = nullptr;
    for (const auto& s : summaries) {
        if (s.config.accountId == cardId) { target = &s; break; }
    }
    if (!target) return;

    wxDialog dlg(this, wxID_ANY, tr("信用卡一键还款", "One-Click Card Repayment"),
                 wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
    auto* sz = new wxBoxSizer(wxVERTICAL);
    auto* grid = new wxFlexGridSizer(2, 6, 10);

    std::vector<int64> fromIds;
    auto* fromChoice = new wxChoice(&dlg, wxID_ANY);
    populateAccountChoice(fromChoice, fromIds, target->config.defaultRepayAccountId);
    const double suggestedAmt = target->billedAmount > 0.0 ? target->billedAmount
                              : (target->currentDebt > 0.0 ? target->currentDebt : 100.0);
    auto* amtCtrl = new wxTextCtrl(&dlg, wxID_ANY, formatMoney(suggestedAmt));
    auto* datePicker = new wxDatePickerCtrl(&dlg, wxID_ANY, wxDateTime::Today());

    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("还款目标卡：", "Target Card:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, target->accountName), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("转出账户：", "Pay From Account:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(fromChoice, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("还款金额：", "Repay Amount:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(amtCtrl, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("还款日期：", "Date:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(datePicker, 1, wxEXPAND);

    sz->Add(grid, 1, wxEXPAND | wxALL, 12);
    sz->Add(dlg.CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
    dlg.SetSizerAndFit(sz);
    dlg.CentreOnParent();

    if (dlg.ShowModal() != wxID_OK) return;
    double amt = 0.0;
    amtCtrl->GetValue().ToDouble(&amt);
    const int64 fromAcct = fromIds[static_cast<size_t>(fromChoice->GetSelection())];

    wxString err;
    if (CreditCardManager::repayCard(cardId, fromAcct, amt, datePicker->GetValue().FormatISODate(), wxEmptyString, &err) <= 0) {
        wxMessageBox(err, tr("还款失败", "Repayment Failed"), wxOK | wxICON_ERROR, this);
        return;
    }

    m_modified = true;
    if (m_bridge.onDataChanged) m_bridge.onDataChanged();
    refreshCards();
    wxMessageBox(tr("还款转账记录已生成！", "Repayment transfer transaction created!"),
                 tr("一键还款", "One-Click Repay"), wxOK | wxICON_INFORMATION, this);
}

// =========================================================================
// Feature 8: HaokeReimburseDialog
// =========================================================================

HaokeReimburseDialog::HaokeReimburseDialog(wxWindow* parent, FrameBridge bridge)
    : wxDialog(parent, wxID_ANY, tr("报销、借出与借入往来追踪", "Reimburse, Lend & Borrow Tracker"),
               wxDefaultPosition, FromDIP(wxSize(840, 520)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_bridge(std::move(bridge))
{
    SetIcon(mmPath::getProgramIcon());
    buildUi();
    refreshList();
    CentreOnParent();
}

void HaokeReimburseDialog::buildUi()
{
    auto* root = new wxBoxSizer(wxVERTICAL);

    auto* topBar = new wxBoxSizer(wxHORIZONTAL);
    topBar->Add(new wxStaticText(this, wxID_ANY, tr("筛选状态：", "Filter:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_filterChoice = new wxChoice(this, wxID_ANY);
    m_filterChoice->Append(tr("待处理 (Pending)", "Pending"));
    m_filterChoice->Append(tr("已核销 (Settled)", "Settled"));
    m_filterChoice->Append(tr("全部 (All)", "All"));
    m_filterChoice->SetSelection(0);
    topBar->Add(m_filterChoice, 0, wxRIGHT, 14);

    m_summaryLabel = new wxStaticText(this, wxID_ANY, wxEmptyString);
    wxFont sf = m_summaryLabel->GetFont();
    sf.MakeBold();
    m_summaryLabel->SetFont(sf);
    topBar->Add(m_summaryLabel, 1, wxALIGN_CENTER_VERTICAL);
    root->Add(topBar, 0, wxEXPAND | wxALL, 8);

    m_listCtrl = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_HRULES);
    m_listCtrl->InsertColumn(0, tr("类型", "Kind"), wxLIST_FORMAT_LEFT, FromDIP(100));
    m_listCtrl->InsertColumn(1, tr("对象/公司/个人", "Counterparty"), wxLIST_FORMAT_LEFT, FromDIP(150));
    m_listCtrl->InsertColumn(2, tr("金额", "Amount"), wxLIST_FORMAT_RIGHT, FromDIP(95));
    m_listCtrl->InsertColumn(3, tr("发生日期", "Date"), wxLIST_FORMAT_LEFT, FromDIP(95));
    m_listCtrl->InsertColumn(4, tr("状态", "Status"), wxLIST_FORMAT_LEFT, FromDIP(115));
    m_listCtrl->InsertColumn(5, tr("备注", "Note"), wxLIST_FORMAT_LEFT, FromDIP(240));
    root->Add(m_listCtrl, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    auto* bar = new wxBoxSizer(wxHORIZONTAL);
    auto* addBtn = new wxButton(this, wxID_ANY, tr("新增报销/借还", "Add Entry"));
    auto* settleBtn = new wxButton(this, wxID_ANY, tr("一键核销到账", "One-Click Settle"));
    settleBtn->SetDefault();
    auto* delBtn = new wxButton(this, wxID_ANY, tr("删除记录", "Delete"));
    auto* closeBtn = new wxButton(this, wxID_CANCEL, tr("关闭", "Close"));
    bar->Add(addBtn, 0, wxRIGHT, 6);
    bar->Add(settleBtn, 0, wxRIGHT, 6);
    bar->Add(delBtn, 0, wxRIGHT, 6);
    bar->AddStretchSpacer();
    bar->Add(closeBtn, 0);
    root->Add(bar, 0, wxEXPAND | wxALL, 8);
    SetSizer(root);

    m_filterChoice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { refreshList(); });
    addBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { addNewEntry(); });
    settleBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { settleSelected(); });
    delBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { deleteSelected(); });
}

void HaokeReimburseDialog::refreshList()
{
    const auto items = ReimburseManager::loadItems();
    const ReimburseTotals tot = ReimburseManager::computeTotals(items);
    m_summaryLabel->SetLabel(wxString::Format(
        tr("待报销：%.2f  |  借出应收：%.2f  |  借入应付：%.2f",
           "Pending Reimburse: %.2f  |  Receivable: %.2f  |  Payable: %.2f"),
        tot.pendingReimburse, tot.pendingLend, tot.pendingBorrow
    ));

    const int filterMode = m_filterChoice->GetSelection();
    m_listCtrl->DeleteAllItems();
    m_listedIds.clear();

    for (const auto& item : items) {
        if (filterMode == 0 && item.status != "pending") continue;
        if (filterMode == 1 && item.status != "settled") continue;
        const long idx = m_listCtrl->InsertItem(static_cast<long>(m_listedIds.size()), ReimburseManager::kindLabel(item.kind));
        m_listedIds.push_back(item.id);
        m_listCtrl->SetItem(idx, 1, item.counterparty);
        m_listCtrl->SetItem(idx, 2, formatMoney(item.expectedAmount));
        m_listCtrl->SetItem(idx, 3, item.createdDate);
        m_listCtrl->SetItem(idx, 4, item.status == "settled"
            ? tr("已核销 ", "Settled ") + item.settledDate
            : tr("待核销", "Pending"));
        m_listCtrl->SetItem(idx, 5, item.note);
        if (item.status == "settled") {
            m_listCtrl->SetItemTextColour(idx, wxColour(130, 130, 130));
        }
    }
}

void HaokeReimburseDialog::addNewEntry()
{
    wxDialog dlg(this, wxID_ANY, tr("新增报销/借还记录", "Add Reimburse / Loan Entry"),
                 wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
    auto* sz = new wxBoxSizer(wxVERTICAL);
    auto* grid = new wxFlexGridSizer(2, 6, 10);

    auto* kindChoice = new wxChoice(&dlg, wxID_ANY);
    kindChoice->Append(tr("待报销（公司/项目垫付）", "Reimburse (Work/Advance)"));
    kindChoice->Append(tr("借出 / 应收款", "Lent (Receivable)"));
    kindChoice->Append(tr("借入 / 应付款", "Borrowed (Payable)"));
    kindChoice->SetSelection(0);

    auto* cpCtrl = new wxTextCtrl(&dlg, wxID_ANY);
    auto* amtCtrl = new wxTextCtrl(&dlg, wxID_ANY);
    auto* datePicker = new wxDatePickerCtrl(&dlg, wxID_ANY, wxDateTime::Today());
    auto* noteCtrl = new wxTextCtrl(&dlg, wxID_ANY);

    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("往来类型：", "Kind:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(kindChoice, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("对方/公司/姓名：", "Counterparty:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(cpCtrl, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("金额：", "Amount:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(amtCtrl, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("发生日期：", "Date:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(datePicker, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("事由备注：", "Note:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(noteCtrl, 1, wxEXPAND);

    sz->Add(grid, 1, wxEXPAND | wxALL, 12);
    sz->Add(dlg.CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
    dlg.SetSizerAndFit(sz);
    dlg.CentreOnParent();

    if (dlg.ShowModal() != wxID_OK) return;
    double amt = 0.0;
    if (!amtCtrl->GetValue().ToDouble(&amt) || amt <= 0.0) {
        wxMessageBox(tr("请输入大于 0 的金额。", "Please enter a valid positive amount."),
                     tr("提示", "Info"), wxOK | wxICON_WARNING, this);
        return;
    }

    ReimburseItem item;
    const int kSel = kindChoice->GetSelection();
    item.kind = (kSel == 1) ? "lend" : (kSel == 2 ? "borrow" : "reimburse");
    item.counterparty = cpCtrl->GetValue().Trim(true).Trim(false);
    if (item.counterparty.empty()) item.counterparty = tr("未命名对象", "Unnamed");
    item.expectedAmount = amt;
    item.createdDate = datePicker->GetValue().FormatISODate();
    item.note = noteCtrl->GetValue();
    item.status = "pending";
    ReimburseManager::addItem(item);
    refreshList();
}

void HaokeReimburseDialog::settleSelected()
{
    const long sel = m_listCtrl->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= m_listedIds.size()) {
        wxMessageBox(tr("请先选择一条待核销记录。", "Please select a pending item first."),
                     tr("一键核销", "One-Click Settle"), wxOK | wxICON_INFORMATION, this);
        return;
    }
    const wxString itemId = m_listedIds[static_cast<size_t>(sel)];
    const auto items = ReimburseManager::loadItems();
    const ReimburseItem* target = nullptr;
    for (const auto& i : items) {
        if (i.id == itemId) { target = &i; break; }
    }
    if (!target || target->status == "settled") {
        wxMessageBox(tr("该记录已完成核销。", "This entry is already settled."),
                     tr("一键核销", "One-Click Settle"), wxOK | wxICON_INFORMATION, this);
        return;
    }

    wxDialog dlg(this, wxID_ANY, tr("一键核销（自动生成回款/还款交易）", "One-Click Settle (Creates Offsetting Transaction)"),
                 wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
    auto* sz = new wxBoxSizer(wxVERTICAL);
    auto* grid = new wxFlexGridSizer(2, 6, 10);

    std::vector<int64> acctIds;
    auto* acctChoice = new wxChoice(&dlg, wxID_ANY);
    populateAccountChoice(acctChoice, acctIds, findDefaultAccountId());
    auto* amtCtrl = new wxTextCtrl(&dlg, wxID_ANY, formatMoney(target->expectedAmount));
    auto* datePicker = new wxDatePickerCtrl(&dlg, wxID_ANY, wxDateTime::Today());

    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("收/付款账户：", "Account:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(acctChoice, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("核销金额：", "Amount:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(amtCtrl, 1, wxEXPAND);
    grid->Add(new wxStaticText(&dlg, wxID_ANY, tr("核销日期：", "Settle Date:")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(datePicker, 1, wxEXPAND);

    sz->Add(grid, 1, wxEXPAND | wxALL, 12);
    sz->Add(dlg.CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 8);
    dlg.SetSizerAndFit(sz);
    dlg.CentreOnParent();

    if (dlg.ShowModal() != wxID_OK) return;
    double amt = target->expectedAmount;
    amtCtrl->GetValue().ToDouble(&amt);

    wxString err;
    if (!ReimburseManager::settleItem(itemId, acctIds[static_cast<size_t>(acctChoice->GetSelection())],
                                      amt, datePicker->GetValue().FormatISODate(), &err)) {
        wxMessageBox(err, tr("核销失败", "Settle Failed"), wxOK | wxICON_ERROR, this);
        return;
    }

    m_modified = true;
    if (m_bridge.onDataChanged) m_bridge.onDataChanged();
    refreshList();
    wxMessageBox(tr("已自动生成冲抵交易并完成核销！", "Offsetting transaction created and entry settled!"),
                 tr("一键核销", "One-Click Settle"), wxOK | wxICON_INFORMATION, this);
}

void HaokeReimburseDialog::deleteSelected()
{
    const long sel = m_listCtrl->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= m_listedIds.size()) return;
    if (wxMessageBox(tr("确认删除该往来追踪标记？（不会删除账本内已有交易）",
                        "Delete this tracker entry? (Existing ledger transactions are not removed)"),
                     tr("确认删除", "Confirm Delete"), wxYES_NO | wxICON_QUESTION, this) != wxYES) {
        return;
    }
    ReimburseManager::deleteItem(m_listedIds[static_cast<size_t>(sel)]);
    refreshList();
}

// =========================================================================
// Feature 4: HaokeSnapshotDialog
// =========================================================================

HaokeSnapshotDialog::HaokeSnapshotDialog(wxWindow* parent, FrameBridge bridge)
    : wxDialog(parent, wxID_ANY, tr("本地快照与一键时光机回滚", "Local Snapshots & One-Click Time-Machine Rollback"),
               wxDefaultPosition, FromDIP(wxSize(820, 500)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_bridge(std::move(bridge))
{
    SetIcon(mmPath::getProgramIcon());
    buildUi();
    refreshList();
    CentreOnParent();
}

void HaokeSnapshotDialog::buildUi()
{
    auto* root = new wxBoxSizer(wxVERTICAL);

    m_dirLabel = new wxStaticText(this, wxID_ANY,
        tr("快照存储目录：", "Snapshot Directory: ") + HaokeSnapshotManager::getSnapshotDir(m_bridge.dbPath));
    root->Add(m_dirLabel, 0, wxEXPAND | wxALL, 8);

    m_listCtrl = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_HRULES);
    m_listCtrl->InsertColumn(0, tr("创建时间", "Created"), wxLIST_FORMAT_LEFT, FromDIP(155));
    m_listCtrl->InsertColumn(1, tr("快照说明", "Reason"), wxLIST_FORMAT_LEFT, FromDIP(260));
    m_listCtrl->InsertColumn(2, tr("大小", "Size"), wxLIST_FORMAT_RIGHT, FromDIP(85));
    m_listCtrl->InsertColumn(3, tr("交易笔数", "Transactions"), wxLIST_FORMAT_RIGHT, FromDIP(85));
    m_listCtrl->InsertColumn(4, "SHA-256", wxLIST_FORMAT_LEFT, FromDIP(180));
    root->Add(m_listCtrl, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    auto* bar = new wxBoxSizer(wxHORIZONTAL);
    auto* createBtn = new wxButton(this, wxID_ANY, tr("立即创建快照", "Create Snapshot Now"));
    auto* restoreBtn = new wxButton(this, wxID_ANY, tr("一键回滚到此快照", "Restore Selected"));
    auto* delBtn = new wxButton(this, wxID_ANY, tr("删除快照", "Delete"));
    auto* openDirBtn = new wxButton(this, wxID_ANY, tr("打开快照目录", "Open Folder"));
    auto* closeBtn = new wxButton(this, wxID_CANCEL, tr("关闭", "Close"));
    bar->Add(createBtn, 0, wxRIGHT, 6);
    bar->Add(restoreBtn, 0, wxRIGHT, 6);
    bar->Add(delBtn, 0, wxRIGHT, 6);
    bar->Add(openDirBtn, 0, wxRIGHT, 6);
    bar->AddStretchSpacer();
    bar->Add(closeBtn, 0);
    root->Add(bar, 0, wxEXPAND | wxALL, 8);
    SetSizer(root);

    createBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { createManualSnapshot(); });
    restoreBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { restoreSelectedSnapshot(); });
    delBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { deleteSelectedSnapshot(); });
    openDirBtn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        const wxString dir = HaokeSnapshotManager::getSnapshotDir(m_bridge.dbPath);
        if (!wxDirExists(dir)) wxFileName::Mkdir(dir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        wxLaunchDefaultApplication(dir);
    });
}

void HaokeSnapshotDialog::refreshList()
{
    m_snapshots = HaokeSnapshotManager::listSnapshots(m_bridge.dbPath);
    m_listCtrl->DeleteAllItems();
    for (size_t i = 0; i < m_snapshots.size(); ++i) {
        const auto& s = m_snapshots[i];
        const long idx = m_listCtrl->InsertItem(static_cast<long>(i), s.createdIso);
        m_listCtrl->SetItem(idx, 1, s.reason);
        m_listCtrl->SetItem(idx, 2, formatFileSize(s.sizeBytes));
        m_listCtrl->SetItem(idx, 3, wxString::Format("%lld", s.trxCount.GetValue()));
        m_listCtrl->SetItem(idx, 4, s.sha256.Left(16));
    }
}

void HaokeSnapshotDialog::createManualSnapshot()
{
    wxTextEntryDialog dlg(this, tr("请输入本次快照备注（可选）：", "Optional snapshot note:"),
                          tr("创建本地快照", "Create Snapshot"), tr("手动安全快照", "Manual Safety Snapshot"));
    if (dlg.ShowModal() != wxID_OK) return;
    wxString err;
    SnapshotInfo info;
    if (!HaokeSnapshotManager::createSnapshot(m_bridge.db, m_bridge.dbPath, dlg.GetValue(), &info, &err)) {
        wxMessageBox(err, tr("创建快照失败", "Snapshot Failed"), wxOK | wxICON_ERROR, this);
        return;
    }
    refreshList();
    wxMessageBox(wxString::Format(tr("快照已创建（%s）", "Snapshot created (%s)"), formatFileSize(info.sizeBytes)),
                 tr("本地快照", "Snapshots"), wxOK | wxICON_INFORMATION, this);
}

void HaokeSnapshotDialog::restoreSelectedSnapshot()
{
    const long sel = m_listCtrl->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= m_snapshots.size()) {
        wxMessageBox(tr("请先选择要恢复的快照版本。", "Please select a snapshot to restore."),
                     tr("一键回滚", "Restore Snapshot"), wxOK | wxICON_INFORMATION, this);
        return;
    }

    const auto& snap = m_snapshots[static_cast<size_t>(sel)];
    const int ans = wxMessageBox(
        wxString::Format(tr("确定将当前账本回滚到 %s（%s）吗？\n\n系统会先自动把当前账本保存一份安全快照，避免误操作丢失数据。",
                            "Restore database to %s (%s)?\n\nA safety snapshot of the current database will be created automatically before restoring."),
                         snap.createdIso, snap.reason),
        tr("确认回滚账本", "Confirm Restore"),
        wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this
    );
    if (ans != wxYES) return;

    if (!m_bridge.onReplaceDatabase) return;
    wxString err;
    if (!m_bridge.onReplaceDatabase(snap.filePath, tr("回滚前自动保护快照", "Pre-restore automatic safety snapshot"), err)) {
        wxMessageBox(err, tr("回滚失败", "Restore Failed"), wxOK | wxICON_ERROR, this);
        return;
    }
    refreshList();
    wxMessageBox(tr("账本已成功回滚并重新加载！", "Database restored and reloaded successfully!"),
                 tr("一键回滚", "Restore Snapshot"), wxOK | wxICON_INFORMATION, this);
}

void HaokeSnapshotDialog::deleteSelectedSnapshot()
{
    const long sel = m_listCtrl->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || static_cast<size_t>(sel) >= m_snapshots.size()) return;
    if (wxMessageBox(tr("确定删除选中的本地快照吗？", "Delete the selected snapshot?"),
                     tr("删除快照", "Delete Snapshot"), wxYES_NO | wxICON_QUESTION, this) != wxYES) {
        return;
    }
    HaokeSnapshotManager::deleteSnapshot(m_snapshots[static_cast<size_t>(sel)]);
    refreshList();
}

} // namespace haoke
