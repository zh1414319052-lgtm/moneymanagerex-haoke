/*******************************************************
 Haoke Community Edition Extension - Feature 2 Support
 Pure C++ ISO/IEC 18004 QR Code Generator (Byte Mode, ECC-L, V1-V10)
 GNU GPL v2.0
 ********************************************************/

#include "HaokeQrCode.h"
#include <wx/dcmemory.h>
#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>

namespace haoke
{

namespace
{

struct VersionSpecL
{
    int version;
    int totalCodewords;
    int eccPerBlock;
    int blocksG1;
    int dataPerBlockG1;
    int blocksG2;
    int dataPerBlockG2;
};

// Standard ISO/IEC 18004 Table 9 for ECC Level L, Versions 1..10
constexpr VersionSpecL kSpecsL[10] = {
    { 1,  26,  7, 1, 19, 0,  0},
    { 2,  44, 10, 1, 34, 0,  0},
    { 3,  70, 15, 1, 55, 0,  0},
    { 4, 100, 20, 1, 80, 0,  0},
    { 5, 134, 26, 1,108, 0,  0},
    { 6, 172, 18, 2, 68, 0,  0},
    { 7, 196, 20, 2, 78, 0,  0},
    { 8, 242, 24, 2, 97, 0,  0},
    { 9, 292, 30, 2,116, 0,  0},
    {10, 346, 18, 2, 68, 2, 69}
};

std::vector<int> alignmentCenters(int version)
{
    switch (version) {
    case 1:  return {};
    case 2:  return {6, 18};
    case 3:  return {6, 22};
    case 4:  return {6, 26};
    case 5:  return {6, 30};
    case 6:  return {6, 34};
    case 7:  return {6, 22, 38};
    case 8:  return {6, 24, 42};
    case 9:  return {6, 26, 46};
    case 10: return {6, 28, 50};
    default: return {};
    }
}

uint8_t gfMul(uint8_t a, uint8_t b)
{
    uint8_t res = 0;
    for (int i = 0; i < 8; ++i) {
        if ((b & 1u) != 0) res ^= a;
        const bool hi = (a & 0x80u) != 0;
        a = static_cast<uint8_t>(a << 1);
        if (hi) a ^= 0x1Du;
        b = static_cast<uint8_t>(b >> 1);
    }
    return res;
}

std::vector<uint8_t> rsGeneratorPoly(int degree)
{
    std::vector<uint8_t> poly(static_cast<size_t>(degree), 0);
    poly.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            poly[static_cast<size_t>(j)] = gfMul(poly[static_cast<size_t>(j)], root);
            if (j + 1 < degree) {
                poly[static_cast<size_t>(j)] ^= poly[static_cast<size_t>(j + 1)];
            }
        }
        root = gfMul(root, 2);
    }
    return poly;
}

std::vector<uint8_t> rsComputeRemainder(const std::vector<uint8_t>& data, const std::vector<uint8_t>& gen)
{
    std::vector<uint8_t> rem(gen.size(), 0);
    for (uint8_t b : data) {
        const uint8_t factor = static_cast<uint8_t>(b ^ rem[0]);
        rem.erase(rem.begin());
        rem.push_back(0);
        for (size_t i = 0; i < gen.size(); ++i) {
            rem[i] ^= gfMul(gen[i], factor);
        }
    }
    return rem;
}

void appendBits(std::vector<uint8_t>& bits, uint32_t value, int count)
{
    for (int i = count - 1; i >= 0; --i) {
        bits.push_back(static_cast<uint8_t>((value >> i) & 1u));
    }
}

uint32_t computeFormatBits(int mask)
{
    // ECC Level L = 01
    const uint32_t data = (1u << 3) | static_cast<uint32_t>(mask & 7);
    uint32_t rem = data;
    for (int i = 0; i < 10; ++i) {
        rem = (rem << 1) ^ (((rem >> 9) & 1u) * 0x537u);
    }
    return ((data << 10) | rem) ^ 0x5412u;
}

uint32_t computeVersionBits(int version)
{
    uint32_t rem = static_cast<uint32_t>(version);
    for (int i = 0; i < 12; ++i) {
        rem = (rem << 1) ^ (((rem >> 11) & 1u) * 0x1F25u);
    }
    return (static_cast<uint32_t>(version) << 12) | rem;
}

int computePenalty(const std::vector<uint8_t>& grid, int n)
{
    int penalty = 0;
    // Rule 1: adjacent modules in row/col
    for (int y = 0; y < n; ++y) {
        int run = 1;
        uint8_t prev = grid[static_cast<size_t>(y * n)];
        for (int x = 1; x < n; ++x) {
            const uint8_t cur = grid[static_cast<size_t>(y * n + x)];
            if (cur == prev) {
                ++run;
                if (run == 5) penalty += 3;
                else if (run > 5) penalty += 1;
            }
            else {
                prev = cur;
                run = 1;
            }
        }
    }
    for (int x = 0; x < n; ++x) {
        int run = 1;
        uint8_t prev = grid[static_cast<size_t>(x)];
        for (int y = 1; y < n; ++y) {
            const uint8_t cur = grid[static_cast<size_t>(y * n + x)];
            if (cur == prev) {
                ++run;
                if (run == 5) penalty += 3;
                else if (run > 5) penalty += 1;
            }
            else {
                prev = cur;
                run = 1;
            }
        }
    }
    // Rule 2: 2x2 blocks
    for (int y = 0; y < n - 1; ++y) {
        for (int x = 0; x < n - 1; ++x) {
            const uint8_t c = grid[static_cast<size_t>(y * n + x)];
            if (c == grid[static_cast<size_t>(y * n + x + 1)]
                && c == grid[static_cast<size_t>((y + 1) * n + x)]
                && c == grid[static_cast<size_t>((y + 1) * n + x + 1)]) {
                penalty += 3;
            }
        }
    }
    // Rule 4: balance of dark modules
    int dark = 0;
    for (uint8_t m : grid) dark += m ? 1 : 0;
    const int total = n * n;
    const int k = std::abs(dark * 20 - total * 10) / total;
    penalty += k * 10;
    return penalty;
}

bool maskCondition(int mask, int x, int y)
{
    switch (mask) {
    case 0: return ((x + y) % 2) == 0;
    case 1: return (y % 2) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((x + y) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) % 2) == 0;
    case 5: return (((x * y) % 2) + ((x * y) % 3)) == 0;
    case 6: return ((((x * y) % 2) + ((x * y) % 3)) % 2) == 0;
    case 7: return ((((x + y) % 2) + ((x * y) % 3)) % 2) == 0;
    default: return false;
    }
}

} // namespace

bool HaokeQrCode::encode(const std::string& utf8Text)
{
    const size_t dataLen = utf8Text.size();
    const VersionSpecL* spec = nullptr;
    for (const auto& s : kSpecsL) {
        const int dataCodewords = s.blocksG1 * s.dataPerBlockG1 + s.blocksG2 * s.dataPerBlockG2;
        const int charCountBits = (s.version <= 9) ? 8 : 16;
        const int neededBits = 4 + charCountBits + static_cast<int>(dataLen) * 8;
        if (neededBits <= dataCodewords * 8) {
            spec = &s;
            break;
        }
    }
    if (!spec) {
        m_size = 0;
        m_modules.clear();
        return false;
    }

    const int version = spec->version;
    const int n = version * 4 + 17;
    const int totalDataCodewords = spec->blocksG1 * spec->dataPerBlockG1 + spec->blocksG2 * spec->dataPerBlockG2;

    // 1. Encode byte-mode bit stream
    std::vector<uint8_t> bits;
    bits.reserve(static_cast<size_t>(totalDataCodewords * 8));
    appendBits(bits, 0x4u, 4); // Byte mode
    appendBits(bits, static_cast<uint32_t>(dataLen), version <= 9 ? 8 : 16);
    for (char ch : utf8Text) {
        appendBits(bits, static_cast<uint8_t>(ch), 8);
    }
    // Terminator (up to 4 zero bits)
    const int capBits = totalDataCodewords * 8;
    const int termBits = std::min(4, capBits - static_cast<int>(bits.size()));
    appendBits(bits, 0u, termBits);
    while ((bits.size() % 8) != 0) bits.push_back(0);

    std::vector<uint8_t> dataCw;
    dataCw.reserve(static_cast<size_t>(totalDataCodewords));
    for (size_t i = 0; i < bits.size(); i += 8) {
        uint8_t b = 0;
        for (int j = 0; j < 8; ++j) {
            b = static_cast<uint8_t>((b << 1) | bits[i + static_cast<size_t>(j)]);
        }
        dataCw.push_back(b);
    }
    for (uint8_t pad = 0xECu; static_cast<int>(dataCw.size()) < totalDataCodewords; pad = (pad == 0xECu ? 0x11u : 0xECu)) {
        dataCw.push_back(pad);
    }

    // 2. Split into RS blocks and interleave data + ECC
    const std::vector<uint8_t> gen = rsGeneratorPoly(spec->eccPerBlock);
    std::vector<std::vector<uint8_t>> dataBlocks;
    std::vector<std::vector<uint8_t>> eccBlocks;
    size_t offset = 0;
    const int totalBlocks = spec->blocksG1 + spec->blocksG2;
    for (int b = 0; b < totalBlocks; ++b) {
        const int sz = (b < spec->blocksG1) ? spec->dataPerBlockG1 : spec->dataPerBlockG2;
        std::vector<uint8_t> blk(dataCw.begin() + static_cast<ptrdiff_t>(offset),
                                 dataCw.begin() + static_cast<ptrdiff_t>(offset + static_cast<size_t>(sz)));
        offset += static_cast<size_t>(sz);
        eccBlocks.push_back(rsComputeRemainder(blk, gen));
        dataBlocks.push_back(std::move(blk));
    }

    std::vector<uint8_t> finalCw;
    finalCw.reserve(static_cast<size_t>(spec->totalCodewords));
    const int maxDataLen = std::max(spec->dataPerBlockG1, spec->dataPerBlockG2);
    for (int i = 0; i < maxDataLen; ++i) {
        for (int b = 0; b < totalBlocks; ++b) {
            if (static_cast<size_t>(i) < dataBlocks[static_cast<size_t>(b)].size()) {
                finalCw.push_back(dataBlocks[static_cast<size_t>(b)][static_cast<size_t>(i)]);
            }
        }
    }
    for (int i = 0; i < spec->eccPerBlock; ++i) {
        for (int b = 0; b < totalBlocks; ++b) {
            finalCw.push_back(eccBlocks[static_cast<size_t>(b)][static_cast<size_t>(i)]);
        }
    }

    // 3. Draw function patterns
    std::vector<uint8_t> base(static_cast<size_t>(n * n), 0);
    std::vector<uint8_t> isFunc(static_cast<size_t>(n * n), 0);

    auto setFunc = [&](int x, int y, bool dark) {
        if (x < 0 || y < 0 || x >= n || y >= n) return;
        base[static_cast<size_t>(y * n + x)] = dark ? 1u : 0u;
        isFunc[static_cast<size_t>(y * n + x)] = 1u;
    };

    auto drawFinder = [&](int cx, int cy) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                const int x = cx + dx;
                const int y = cy + dy;
                if (x < 0 || y < 0 || x >= n || y >= n) continue;
                const int dist = std::max(std::abs(dx), std::abs(dy));
                const bool dark = (dist != 2 && dist != 4);
                setFunc(x, y, dark);
            }
        }
    };

    drawFinder(3, 3);
    drawFinder(n - 4, 3);
    drawFinder(3, n - 4);

    // Timing patterns
    for (int i = 0; i < n; ++i) {
        if (!isFunc[static_cast<size_t>(6 * n + i)]) setFunc(i, 6, (i % 2) == 0);
        if (!isFunc[static_cast<size_t>(i * n + 6)]) setFunc(6, i, (i % 2) == 0);
    }

    // Alignment patterns
    const auto centers = alignmentCenters(version);
    for (int cy : centers) {
        for (int cx : centers) {
            const bool overlapsFinder =
                (cx == 6 && cy == 6) || (cx == 6 && cy == n - 7) || (cx == n - 7 && cy == 6);
            if (overlapsFinder) continue;
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    const int dist = std::max(std::abs(dx), std::abs(dy));
                    setFunc(cx + dx, cy + dy, dist != 1);
                }
            }
        }
    }

    // Reserve format areas + dark module
    for (int i = 0; i <= 8; ++i) {
        if (i != 6) {
            setFunc(8, i, false);
            setFunc(i, 8, false);
        }
    }
    for (int i = 0; i < 8; ++i) {
        setFunc(n - 1 - i, 8, false);
        setFunc(8, n - 1 - i, false);
    }
    setFunc(8, n - 8, true); // dark module

    // Version info for v >= 7
    if (version >= 7) {
        const uint32_t vbits = computeVersionBits(version);
        for (int i = 0; i < 18; ++i) {
            const bool dark = ((vbits >> i) & 1u) != 0;
            const int a = n - 11 + (i % 3);
            const int b = i / 3;
            setFunc(a, b, dark);
            setFunc(b, a, dark);
        }
    }

    // 4. Place data bits in zigzag order
    size_t bitIdx = 0;
    const size_t totalDataBits = finalCw.size() * 8;
    for (int right = n - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        const bool upward = (((right + 1) & 2) == 0);
        for (int vert = 0; vert < n; ++vert) {
            const int y = upward ? (n - 1 - vert) : vert;
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                if (isFunc[static_cast<size_t>(y * n + x)]) continue;
                bool dark = false;
                if (bitIdx < totalDataBits) {
                    dark = ((finalCw[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1u) != 0;
                }
                base[static_cast<size_t>(y * n + x)] = dark ? 1u : 0u;
                ++bitIdx;
            }
        }
    }

    // 5. Try all 8 masks and choose lowest penalty
    int bestPenalty = INT_MAX;
    std::vector<uint8_t> bestGrid;

    for (int mask = 0; mask < 8; ++mask) {
        std::vector<uint8_t> grid = base;
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                if (!isFunc[static_cast<size_t>(y * n + x)] && maskCondition(mask, x, y)) {
                    grid[static_cast<size_t>(y * n + x)] ^= 1u;
                }
            }
        }

        // Write format info bits for this mask
        const uint32_t fbits = computeFormatBits(mask);
        auto setGrid = [&](int x, int y, bool dark) {
            grid[static_cast<size_t>(y * n + x)] = dark ? 1u : 0u;
        };
        for (int i = 0; i <= 5; ++i) setGrid(8, i, ((fbits >> i) & 1u) != 0);
        setGrid(8, 7, ((fbits >> 6) & 1u) != 0);
        setGrid(8, 8, ((fbits >> 7) & 1u) != 0);
        setGrid(7, 8, ((fbits >> 8) & 1u) != 0);
        for (int i = 9; i < 15; ++i) setGrid(14 - i, 8, ((fbits >> i) & 1u) != 0);

        for (int i = 0; i < 8; ++i) setGrid(n - 1 - i, 8, ((fbits >> i) & 1u) != 0);
        for (int i = 8; i < 15; ++i) setGrid(8, n - 15 + i, ((fbits >> i) & 1u) != 0);
        setGrid(8, n - 8, true);

        const int pen = computePenalty(grid, n);
        if (pen < bestPenalty) {
            bestPenalty = pen;
            bestGrid = std::move(grid);
        }
    }

    m_size = n;
    m_modules = std::move(bestGrid);
    return true;
}

bool HaokeQrCode::module(int x, int y) const
{
    if (x < 0 || y < 0 || x >= m_size || y >= m_size) return false;
    return m_modules[static_cast<size_t>(y * m_size + x)] != 0;
}

wxBitmap HaokeQrCode::toBitmap(int scale, int quietZone) const
{
    if (m_size <= 0 || scale <= 0) return wxNullBitmap;
    const int px = (m_size + quietZone * 2) * scale;
    wxBitmap bmp(px, px, 24);
    wxMemoryDC dc(bmp);
    dc.SetBackground(*wxWHITE_BRUSH);
    dc.Clear();
    dc.SetBrush(*wxBLACK_BRUSH);
    dc.SetPen(*wxTRANSPARENT_PEN);
    for (int y = 0; y < m_size; ++y) {
        for (int x = 0; x < m_size; ++x) {
            if (module(x, y)) {
                dc.DrawRectangle((x + quietZone) * scale, (y + quietZone) * scale, scale, scale);
            }
        }
    }
    dc.SelectObject(wxNullBitmap);
    return bmp;
}

} // namespace haoke
