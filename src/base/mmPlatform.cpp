/*******************************************************
 Copyright (C) 2006 Madhan Kanagavel
 Copyright (C) 2013-2022 Nikolay Akimov
 Copyright (C) 2021-2024 Mark Whalley (mark@ipx.co.uk)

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

#include "mmPlatform.h"

#include <wx/string.h>
#include <wx/platinfo.h>

const wxString mmPlatform::platformType()
{
    return wxPlatformInfo::Get().GetOperatingSystemFamilyName().substr(0, 3).MakeLower();
}

wxLanguage mmPlatform::resolvePrimaryUiLanguage()
{
    wxString tag = primarySystemLanguageTag();
    tag.Trim(true).Trim(false);
    tag.MakeLower();
    tag.Replace("_", "-");

    // Strip encoding / modifier suffixes such as ".utf-8" or "@euro".
    const int dotPos = tag.Find('.');
    if (dotPos != wxNOT_FOUND)
        tag = tag.Left(dotPos);
    const int atPos = tag.Find('@');
    if (atPos != wxNOT_FOUND)
        tag = tag.Left(atPos);

    // Extract only the primary language subtag of the first OS language entry.
    const int dashPos = tag.Find('-');
    const wxString primarySubtag = (dashPos != wxNOT_FOUND) ? tag.Left(dashPos) : tag;
    if (primarySubtag == "zh")
        return wxLANGUAGE_CHINESE_SIMPLIFIED;

    return wxLANGUAGE_ENGLISH_US;
}
