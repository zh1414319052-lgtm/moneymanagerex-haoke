/*******************************************************
 Haoke Community Edition Extension - Feature 2 Support
 Pure C++ ISO/IEC 18004 QR Code Generator (Byte Mode, ECC-L, V1-V10)
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include <string>
#include <vector>

namespace haoke
{

class HaokeQrCode
{
public:
    bool encode(const std::string& utf8Text);
    int size() const { return m_size; }
    bool module(int x, int y) const;
    wxBitmap toBitmap(int scale = 6, int quietZone = 4) const;

private:
    int m_size = 0;
    std::vector<uint8_t> m_modules;
};

} // namespace haoke
