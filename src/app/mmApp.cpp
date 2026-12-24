/*******************************************************
 Copyright (C) 2006 Madhan Kanagavel
 Copyright (C) 2022 Mark Whalley (mark@ipx.co.uk)

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 2 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 ********************************************************/

#include "mmApp.h"

#include <algorithm>
#include "base/_defs.h"
#include <wx/cmdline.h>
#include <wx/display.h>
#include <wx/fs_arc.h>
#include <wx/fs_filter.h>
#include <wx/fs_mem.h>
#include <wx/imagpng.h>
#include <wx/mstream.h>

#include "base/_constants.h"
#include "base/mmPlatform.h"
#include "util/mmPath.h"
#include "util/mmDateRange2.h"
#include "util/_util.h"
#include "util/_simple.h"
#include "model/SettingModel.h"
#include "model/UsageModel.h"
#include "haoke/HaokeUpdater.h"
#include "mmFrame.h"
#include <iostream>

//----------------------------------------------------------------------------
wxIMPLEMENT_APP(mmApp);
//----------------------------------------------------------------------------

static const wxCmdLineEntryDesc g_cmdLineDesc[] = {
    { wxCMD_LINE_SWITCH, "h", "help", "", wxCMD_LINE_VAL_NONE, wxCMD_LINE_OPTION_HELP },
    { wxCMD_LINE_SWITCH, "s", "silent", "Do not show warning messages at startup.", wxCMD_LINE_VAL_NONE, wxCMD_LINE_PARAM_OPTIONAL },
    { wxCMD_LINE_SWITCH, "", "haoke-self-test-updater", "Run built-in Ed25519 signed update verifier self-test.", wxCMD_LINE_VAL_NONE, wxCMD_LINE_PARAM_OPTIONAL },
    { wxCMD_LINE_OPTION, "i", "mmexini",
      "where <str> is a path to mmexini.db3"
      "\n\nTo open a determined database(.mmb) file from a shortcut or command line, set the path to the database file as a parameter."
      "\n\nThe file with the application settings mmexini.db3 can be used separately."
      " Otherwise, it is taken from the home directory or the root folder of the application.", wxCMD_LINE_VAL_STRING, 0 },
    { wxCMD_LINE_PARAM, nullptr, nullptr, wxT_2("database file"), wxCMD_LINE_VAL_STRING, wxCMD_LINE_PARAM_OPTIONAL },
    { wxCMD_LINE_NONE, nullptr, nullptr, nullptr, wxCMD_LINE_VAL_NONE, 0 }
};

//----------------------------------------------------------------------------

mmApp::mmApp()
    : m_optParam1(wxEmptyString), m_optParam2(wxEmptyString), m_lang(wxLANGUAGE_UNKNOWN),
      m_locale(wxLANGUAGE_DEFAULT)
{
#if wxUSE_ON_FATAL_EXCEPTION
    // catch fatal exceptions
    wxHandleFatalExceptions(true);
#endif
}

wxLanguage mmApp::getGUILanguage() const
{
    return this->m_lang;
}

wxLanguage mmApp::getEffectiveGUILanguage() const
{
    return this->m_effective_lang;
}

static bool isChineseLanguageId(wxLanguage lang)
{
    return lang == wxLANGUAGE_CHINESE
        || lang == wxLANGUAGE_CHINESE_SIMPLIFIED
        || lang == wxLANGUAGE_CHINESE_SINGAPORE
        || lang == wxLANGUAGE_CHINESE_TRADITIONAL
        || lang == wxLANGUAGE_CHINESE_TAIWAN
        || lang == wxLANGUAGE_CHINESE_HONGKONG
        || lang == wxLANGUAGE_CHINESE_MACAU;
}

bool mmApp::setGUILanguage(wxLanguage lang, bool persist)
{
    const wxLanguage normalizedPref = (lang == wxLANGUAGE_UNKNOWN) ? wxLANGUAGE_DEFAULT : lang;
    wxLanguage effectiveLang = (normalizedPref == wxLANGUAGE_DEFAULT)
        ? mmPlatform::resolvePrimaryUiLanguage()
        : normalizedPref;

    // Map all Chinese variants in auto-follow mode (and generic Chinese) to Simplified Chinese.
    if (normalizedPref == wxLANGUAGE_DEFAULT && isChineseLanguageId(effectiveLang)) {
        effectiveLang = wxLANGUAGE_CHINESE_SIMPLIFIED;
    }

    if (normalizedPref == this->m_lang && effectiveLang == this->m_effective_lang && this->m_lang != wxLANGUAGE_UNKNOWN)
        return false;

    wxTranslations* trans = new wxTranslations;

    // Add the common UI Language translation catalog
    trans->SetLanguage(wxLANGUAGE_ENGLISH_US);
    trans->AddCatalog("common", wxLANGUAGE_ENGLISH_US);

    bool loaded = false;
    if (effectiveLang == wxLANGUAGE_ENGLISH_US || effectiveLang == wxLANGUAGE_ENGLISH) {
        // Explicit English UI: never let wxWidgets scan secondary OS languages (e.g. [en-US, zh-CN]).
        trans->SetLanguage(wxLANGUAGE_ENGLISH_US);
        loaded = true;
    }
    else {
        trans->SetLanguage(effectiveLang);
        if (!trans->AddStdCatalog()) {
            wxLogDebug("ERROR: mmApp::setGUILanguage(): cannot add std catalog");
        }
        loaded = trans->AddCatalog("mmex", wxLANGUAGE_ENGLISH_US);
    }

    if (loaded) {
        wxTranslations::Set(trans);
        this->m_lang = normalizedPref;
        this->m_effective_lang = effectiveLang;
        mmex::setActiveChineseUI(isChineseLanguageId(effectiveLang));
        if (persist) {
            PrefModel::instance().saveLanguage(normalizedPref);
        }
        return true;
    }
    else {
        wxArrayString lang_files = trans->GetAvailableTranslations("mmex");
        if (lang_files.Index("en_US") == wxNOT_FOUND)
            lang_files.Add("en_US");
        wxArrayString lang_names;
        for (const auto& file : lang_files) {
            const wxLanguageInfo* info = wxLocale::FindLanguageInfo(file);
            if (info) {
                lang_names.Add(wxGetTranslation(info->Description));
            }
        }
        lang_names.Sort();

        wxString languages_list;
        for (const auto& name : lang_names) {
            languages_list += (languages_list.empty() ? "" : ", ") + name;
        }

        wxString msg;
        if (lang != wxLANGUAGE_UNKNOWN) {
            wxString best;
#if wxCHECK_VERSION(3, 1, 2) && !wxCHECK_VERSION(3, 1, 3)
            // workaround for https://github.com/wxWidgets/wxWidgets/pull/1082
            wxArrayString all = trans->GetAcceptableTranslations("mmex");
            best = all.IsEmpty() ? "" : all[0];
#else
            best = trans->GetBestTranslation("mmex");
#endif
            msg = wxString::Format("Cannot load a translation for the language: %s", best);
            lang = wxLANGUAGE_UNKNOWN;
        }
        if (lang == wxLANGUAGE_UNKNOWN) {
            msg += "\n\n";
            msg += wxString::Format(
                "Please use the Switch Application Language option in "
                "View menu to select one of the following available languages:\n\n%s",
                languages_list
            );
            m_lang = wxLANGUAGE_DEFAULT;
            m_effective_lang = wxLANGUAGE_ENGLISH_US;
            mmex::setActiveChineseUI(false);
            if (persist) {
                PrefModel::instance().saveLanguage(m_lang);
            }
        }

        wxDELETE(trans);
        mmErrorDialogs::MessageWarning(nullptr, msg, "Language change");
        return false;
    }
}

void mmApp::OnInitCmdLine(wxCmdLineParser& parser)
{
    parser.SetDesc(g_cmdLineDesc);
}

bool mmApp::OnCmdLineParsed(wxCmdLineParser& parser)
{
    wxString ini_file;
    if (parser.Found("i", &ini_file))
        m_optParam2 = ini_file;

    if (parser.GetParamCount() > 0)
        m_optParam1 = parser.GetParam(0);

    if (parser.FoundSwitch("s")) {
        m_optParamSilent = true;
    }

    return true;
}

//----------------------------------------------------------------------------
/*
    See also: wxStackWalker, wxDebugReportUpload.
*/
void mmApp::ReportFatalException(wxDebugReport::Context ctx)
{
    // TODO email it or upload it
    wxDebugReportCompress report;

    if (!report.IsOk()) {
        wxSafeShowMessage(
            mmex::getProgramName(),
            _t("Fatal error occured.\nApplication will be terminated.")
        );
    }

    report.AddAll(ctx);

    wxDebugReportPreviewStd preview;

    if (preview.Show(report) && report.Process()) {
        report.Reset();
    }
}

// This method allows catching the exceptions thrown by any event handler.
void mmApp::HandleEvent(wxEvtHandler* handler, wxEventFunction func, wxEvent& event) const
{
    try {
        wxApp::HandleEvent(handler, func, event);
    }
    catch (const wxSQLite3Exception& e) {
        wxLogError(e.GetMessage());
    }
    catch (const std::exception& e) {
        wxLogError("%s", e.what());
    }
}

int mmApp::FilterEvent(wxEvent& event)
{
    int ret = wxApp::FilterEvent(event);

    if (event.GetEventType() == wxEVT_SHOW) {
        wxWindow* win = static_cast<wxWindow*>(event.GetEventObject());

        // wxDialog & wxFrame http://docs.wxwidgets.org/trunk/classwx_top_level_window.html
        if (win && win->IsTopLevel() && win != this->m_frame) {
            UsageModel::instance().pageview(win);
        }
    }

    return ret;
}

//----------------------------------------------------------------------------

void mmApp::OnFatalException()
{
    ReportFatalException(wxDebugReport::Context_Exception);
}

bool OnInitImpl(mmApp* app)
{
    bool ok = true;

    app->SetAppName(mmPlatform::appName());

    app->SetSettingDB(new wxSQLite3Database());
    wxString file_path = mmPath::getPathUser(mmPath::SETTINGS);
    if (!app->GetIniParam().empty()) {
        if (wxFileName::FileExists(app->GetIniParam())) {
            file_path = app->GetIniParam();
        }
    }
    app->GetSettingDB()->Open(file_path);
    SettingModel::instance(app->GetSettingDB());

    SettingModel::instance().shrinkUsageTable();
    UsageModel::instance(app->GetSettingDB());

    /* Load general MMEX Custom Settings */
    PrefModel::instance().load(false);

    // checks (only in Debug build)
#ifndef NDEBUG
    ok = ok && mmDateRange2::debug();
#endif

    /* initialize GUI with primary OS language (never scanning secondary OS locales) */
    {
        const wxLanguage initialLang = mmPlatform::resolvePrimaryUiLanguage();
        wxTranslations* trans = new wxTranslations;
        trans->SetLanguage(wxLANGUAGE_ENGLISH_US);
        trans->AddCatalog("common", wxLANGUAGE_ENGLISH_US);
        if (initialLang != wxLANGUAGE_ENGLISH_US) {
            trans->SetLanguage(initialLang);
            trans->AddStdCatalog();
            trans->AddCatalog("mmex", wxLANGUAGE_ENGLISH_US);
        }
        wxTranslations::Set(trans);
        mmex::setActiveChineseUI(initialLang == wxLANGUAGE_CHINESE_SIMPLIFIED);
    }

    wxImage::AddHandler(new wxPNGHandler);
    // Resource files
#if defined(__WXMSW__) || defined(__WXMAC__)

    wxFileSystem::AddHandler(new wxMemoryFSHandler);

    wxLogDebug("{{{ OnInitImpl(): Copy files from resources to VFS");
    const wxString res_dir = mmPlatform::resourceDir().GetPathWithSep();
    wxArrayString files_array;
    wxDir::GetAllFiles(res_dir, &files_array);
    for (const auto& source_file : files_array) {
        if (wxFileName::FileExists(source_file)) {
            const auto file_name = wxFileName(source_file).GetFullName();
            const auto file_etx = wxFileName(file_name).GetExt();
            if (wxString("mo|css|mmextheme|grm|strings|icns").Contains(file_etx)
                || source_file.Contains(".lproj"))
                continue;

            wxFileInputStream input(source_file);
            wxMemoryOutputStream memOut(nullptr);
            input.Read(memOut);
            wxStreamBuffer* buffer = memOut.GetOutputStreamBuffer();
            wxLogDebug("%s", file_name);
            wxMemoryFSHandler::AddFile(file_name, buffer->GetBufferStart(), buffer->GetBufferSize());
        }
    }
    wxLogDebug("}}}");

#else

    const wxString resDir = mmPlatform::resourceDir().GetPathWithSep();
    const wxString tempDir = mmPath::getTempFolder();
    wxFileName::Mkdir(tempDir, 511, wxPATH_MKDIR_FULL);
    wxArrayString filesArray;
    wxDir::GetAllFiles(resDir, &filesArray);
    for (const auto& sourceFile : filesArray) {
        const wxString repFile = tempDir + wxFileName(sourceFile).GetFullName();
        const auto file_etx = wxFileName(repFile).GetExt();
        if (wxString("mo|css|mmextheme|grm").Contains(file_etx))
            continue;

        if (::wxFileExists(sourceFile)) {
            if (!::wxFileExists(repFile) ||
                wxFileName(sourceFile).GetModificationTime() > wxFileName(repFile).GetModificationTime()
            ) {
                if (!::wxCopyFile(sourceFile, repFile))
                    wxLogError("Could not copy %s !", sourceFile);
                else
                    wxLogDebug("Coping file:\n %s \nto\n %s", sourceFile, repFile);
            }
        }
    }

#endif

#if defined(__WXMSW__)
    // https://msdn.microsoft.com/en-us/library/ee330730(v=vs.85).aspx
    // https://kevinragsdale.net/windows-10-and-the-web-browser-control/
    wxRegKey Key(wxRegKey::HKCU, R"(Software\Microsoft\Internet Explorer\Main\FeatureControl\FEATURE_BROWSER_EMULATION)");
    if (!(Key.Create(true) && Key.SetValue(wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetFullName(), 11001)))
        wxASSERT(false);

    wxRegKey theme_key(wxRegKey::HKCU, R"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)");
    if (theme_key.Exists() && theme_key.HasValue("AppsUseLightTheme"))
    {
        long AppsUseLightTheme;
        theme_key.QueryValue("AppsUseLightTheme", &AppsUseLightTheme);
        wxLogDebug("App Use Light Theme: %s", AppsUseLightTheme ? "True" : "False");
    }

#endif

    /* Initialize CURL */
    curl_global_init(CURL_GLOBAL_ALL);

    /* Initialize Image Handlers */
    wxInitAllImageHandlers();

    /* set preferred GUI language without overwriting follow-system preference */
    app->setGUILanguage(PrefModel::instance().getLanguageID(), false);

    wxRect rect = GetDefaultMonitorRect();
    // Use primary display client area (excluding taskbar/dock) to avoid overflow on 150% DPI screens.
    if (wxDisplay::GetCount() > 0) {
        wxRect clientArea = wxDisplay(0u).GetClientArea();
        if (!clientArea.IsEmpty()) {
            rect = clientArea;
        }
    }
    int defValW = std::min(rect.GetWidth() * 4 / 5, std::max(rect.GetWidth() - 40, 640));
    int defValH = std::min(rect.GetHeight() * 4 / 5, std::max(rect.GetHeight() - 40, 520));
    int defValX = rect.GetX() + std::max(0, (rect.GetWidth() - defValW) / 2);
    int defValY = rect.GetY() + std::max(0, (rect.GetHeight() - defValH) / 2);

    // Load Dimensions of Window, if not found use the 'sensible' values
    int valX = SettingModel::instance().getInt("ORIGINX", defValX);
    int valY = SettingModel::instance().getInt("ORIGINY", defValY);
    int valW = SettingModel::instance().getInt("SIZEW", defValW);
    int valH = SettingModel::instance().getInt("SIZEH", defValH);

    // Check if it 'fits' into any of the windows
    // -- 'fit' means either an exact fit or at least 20% of application is on a visible window)
    bool itFits = false;
    wxRect matchedArea = rect;
    for (unsigned int i = 0; i < wxDisplay::GetCount(); i++) {
        wxSharedPtr<wxDisplay> display(new wxDisplay(i));

        wxRect displayRect = display->GetClientArea();
        if (displayRect.IsEmpty())
            displayRect = display->GetGeometry();
        wxRect savedPosition(valX, valY, valW, valH);

        // Check for exact fit.
        if (displayRect.Contains(savedPosition)) {
            itFits = true;
            matchedArea = displayRect;
            break;
        }

        // Check for partial fit

        // Grab now as the Intersect will replace these
        int dispWidth = displayRect.GetWidth();
        int dispHeight = displayRect.GetHeight();

        wxRect intersectRect = displayRect.Intersect(savedPosition);
        double percent;
        if (intersectRect.IsEmpty())
            percent = 0;
        else
            percent = static_cast<double>(intersectRect.GetWidth() * intersectRect.GetHeight()) * 2.0 /
                      static_cast<double>(dispWidth * dispHeight + savedPosition.GetWidth() * savedPosition.GetHeight());

        if (percent > 0.2) {
            itFits = true;
            matchedArea = displayRect;
            break;
        }
    }

    // If it doesn't fit then give it the 'sensible' default
    if (!itFits) {
        valX = defValX;
        valY = defValY;
        valW = defValW;
        valH = defValH;
    }
    else {
        // Clamp restored window geometry inside the display client area (150% DPI safety).
        if (valW > matchedArea.GetWidth()) valW = matchedArea.GetWidth();
        if (valH > matchedArea.GetHeight()) valH = matchedArea.GetHeight();
        if (valX < matchedArea.GetX()) valX = matchedArea.GetX();
        if (valY < matchedArea.GetY()) valY = matchedArea.GetY();
        if (valX + valW > matchedArea.GetRight() + 1)
            valX = std::max(matchedArea.GetX(), matchedArea.GetRight() + 1 - valW);
        if (valY + valH > matchedArea.GetBottom() + 1)
            valY = std::max(matchedArea.GetY(), matchedArea.GetBottom() + 1 - valH);
    }

    app->m_frame = new mmFrame(app, mmex::getProgramName(), wxPoint(valX, valY), wxSize(valW, valH));
    #ifdef __WXMSW__
        enableMSWDarkMode(app->m_frame, mmPlatform::isDarkMode());
    #endif

    ok = ok && app->m_frame->Show();

    /* Was App Maximized? */
    bool isMax = SettingModel::instance().getBool("ISMAXIMIZED", true);
    if (isMax)
        app->m_frame->Maximize(true);

    // success: wxApp::OnRun() will be called which will enter the main message
    // loop and the application will run. If we returned FALSE here, the
    // application would exit immediately.

    return ok;
}

//----------------------------------------------------------------------------
bool mmApp::OnInit()
{
    bool ok = false;

    try {
        for (int i = 1; i < argc; ++i) {
            if (wxString(argv[i]) == "--haoke-self-test-updater") {
                std::string report;
                const bool pass = haoke::HaokeUpdater::runBuiltInFixtureSelfTest(&report);
                std::cout << "HAOKE_UPDATER_SELF_TEST=" << (pass ? "PASS" : "FAIL")
                          << " " << report << std::endl;
                std::exit(pass ? 0 : 1);
            }
        }
        ok = wxApp::OnInit() && OnInitImpl(this);
    }
    catch (const wxSQLite3Exception& e) {
        wxLogError(e.GetMessage());
    }
    catch (const std::exception& e) {
        wxLogError("%s", e.what());
    }

    if (!ok) {
        wxSharedPtr<wxSQLite3Database> db;
        db = GetSettingDB();
        if (db) {
            db->Close();
        }
    }

    return ok;
}

int mmApp::OnExit()
{
    wxLogDebug("{{{ mmApp::OnExit()");

#if defined(__WINDOWS__)
    if (m_frame && !m_frame->IsBeingDeleted())   //TBD: Is it necessary under Windows?
        m_frame->Destroy();
#endif

    wxString rj = UsageModel::instance().to_json();
    wxLogDebug("RapidJson\n%s", rj);

    UsageData new_usage_d = UsageData();
    new_usage_d.m_date = mmDate::today().isoDate();
    new_usage_d.m_json_content = rj;
    UsageModel::instance().add_data_n(new_usage_d);

    if (m_setting_db) {
        m_setting_db->Close();
        m_setting_db->ShutdownSQLite();
    }

    /* CURL Cleanup */
    curl_global_cleanup();

    // Delete mmex temp folder for current user
    wxFileName::Rmdir(mmPath::getTempFolder(), wxPATH_RMDIR_RECURSIVE);

    wxLogDebug("}}}");
    return 0;
}

#if defined(__WXMAC__)
// Handle a closure for OSX dock correctly

bool findModal(wxWindow* w)
{
    wxWindowList& children = w->GetChildren();
    for (wxWindowList::compatibility_iterator it = children.GetFirst(); it; it = it->GetNext()) {
        wxWindow* current = static_cast<wxWindow*>(it->GetData());
        wxLogDebug("  Name [%s]", current->GetName());
        if (current->IsKindOf(CLASSINFO(wxDialog)))
            return true;
        else if (findModal(current))
            return true;
    }
    return false;
}
bool mmApp::OSXOnShouldTerminate()
{
    wxLogDebug("Called: OSXOnShouldTerminate");

    // Don't allow closure if dialogs are open
    bool modalExists = findModal(GetTopWindow());
    if (!modalExists)
        this->GetTopWindow()->Close();
    return true;
}
#endif
