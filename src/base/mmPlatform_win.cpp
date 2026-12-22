/*******************************************************
Copyright (C) 2009 VaDiM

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

#include "_defs.h"
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/settings.h>
#include <windows.h>
#include <vector>

#include "mmPlatform.h"
#include "model/PrefModel.h"

// The root directory of the installation of MMEX.
static const wxFileName GetInstallDir()
{
    const wxStandardPathsBase& p = wxStandardPaths::Get();
    wxFileName fname(p.GetExecutablePath());

    const wxArrayString& dirs = fname.GetDirs();

    // bin\mmex.exe
    if (dirs.Last().Upper() == "BIN")
        fname.RemoveLastDir();

    return fname;
}

const wxString mmPlatform::appName()
{
    return "MoneyManagerEx";
}

const wxFileName mmPlatform::shareDir()
{
    static wxFileName fname(GetInstallDir());
    return fname;
}

const wxFileName mmPlatform::docDir()
{
    return mmPlatform::shareDir();
}

const wxFileName mmPlatform::resourceDir()
{
    static wxFileName fname;
    if (fname.IsOk())
        return fname;

    fname = mmPlatform::shareDir();
    fname.AppendDir("res");

    return fname;
}

// FIXME: inconsistent with other platforms.
// TODO: Move PrefModel conditions to PrefModel::instance()::isDarkMode().
bool mmPlatform::isDarkMode()
{
    return (PrefModel::instance().getThemeMode() == PrefModel::THEME_MODE::DARK || (
        PrefModel::instance().getThemeMode() == PrefModel::THEME_MODE::AUTO &&
        wxSystemSettings::GetAppearance().AreAppsDark()
    ));
}

wxString mmPlatform::primarySystemLanguageTag()
{
    ULONG numLanguages = 0;
    ULONG cchBuffer = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numLanguages, nullptr, &cchBuffer) && cchBuffer > 1) {
        std::vector<wchar_t> buffer(cchBuffer, L'\0');
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numLanguages, buffer.data(), &cchBuffer) && numLanguages > 0) {
            // Double-null-terminated multi-sz list; the first NUL-terminated string is the primary UI language.
            return wxString(buffer.data());
        }
    }

    wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = { 0 };
    if (GetUserDefaultLocaleName(localeName, LOCALE_NAME_MAX_LENGTH) > 0) {
        return wxString(localeName);
    }

    return wxEmptyString;
}
