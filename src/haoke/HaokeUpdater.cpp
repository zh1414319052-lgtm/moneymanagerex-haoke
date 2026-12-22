/*******************************************************
 Haoke Community Edition - Signed Client Updates v2 (Windows & macOS)
 Self-contained RFC 8032 Ed25519 (Ref10/TweetNaCl public-domain arithmetic)
 + strict libcurl HTTPS client + RapidJSON validation + wxDialog UI.
 Zero C-style casts (safe under Clang -Werror=old-style-cast and MSVC /W4).
 GNU GPL v2.0
 ********************************************************/

#include "HaokeUpdater.h"
#include "HaokeCommon.h"

#include "model/SettingModel.h"

#include <curl/curl.h>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <wx/app.h>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/utils.h>
#include <wx/window.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <set>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace haoke
{

namespace
{

constexpr int64_t kDayMs = 86400000LL;
constexpr int64_t kAutoIntervalMs = 60000LL;
constexpr int64_t kClockSkewMs = 300000LL;
constexpr size_t kMaxEnvelopeBytes = 65536U;
constexpr size_t kMaxPayloadBytes = 32768U;
constexpr long kTimeoutSec = 12L;

std::atomic<int> g_generation{0};
std::atomic<bool> g_inFlight{false};

// =========================================================================
// 1. Minimal SHA-256 & SHA-512 (RFC 6234, zero external crypto deps)
// =========================================================================

inline uint32_t rotr32(uint32_t x, uint32_t n) { return (x >> n) | (x << (32U - n)); }
inline uint64_t rotr64(uint64_t x, uint64_t n) { return (x >> n) | (x << (64U - n)); }

std::string sha256HexBytes(const uint8_t* data, size_t len)
{
    static constexpr uint32_t K[64] = {
        0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
        0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
        0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
        0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
        0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
        0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
        0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
        0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U
    };
    uint32_t h[8] = {
        0x6a09e667U,0xbb67ae85U,0x3c6ef372U,0xa54ff53aU,
        0x510e527fU,0x9b05688cU,0x1f83d9abU,0x5be0cd19U
    };
    std::vector<uint8_t> msg(data, data + len);
    const uint64_t bitLen = static_cast<uint64_t>(len) * 8ULL;
    msg.push_back(0x80U);
    while ((msg.size() % 64U) != 56U) msg.push_back(0U);
    for (int i = 7; i >= 0; --i) {
        msg.push_back(static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFFU));
    }
    for (size_t off = 0; off < msg.size(); off += 64U) {
        uint32_t w[64] = {};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(msg[off + i * 4U]) << 24U)
                 | (static_cast<uint32_t>(msg[off + i * 4U + 1U]) << 16U)
                 | (static_cast<uint32_t>(msg[off + i * 4U + 2U]) << 8U)
                 | static_cast<uint32_t>(msg[off + i * 4U + 3U]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3U);
            const uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10U);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            const uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (int i = 0; i < 8; ++i) {
        for (int s = 28; s >= 0; s -= 4) {
            out.push_back(kHex[(h[i] >> s) & 0xFU]);
        }
    }
    return out;
}

void sha512Compute(const uint8_t* data, size_t len, uint8_t out[64])
{
    static constexpr uint64_t K[80] = {
        0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
        0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
        0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
        0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
    };
    uint64_t h[8] = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL
    };
    std::vector<uint8_t> msg(data, data + len);
    const uint64_t bitLenLo = static_cast<uint64_t>(len) * 8ULL;
    const uint64_t bitLenHi = static_cast<uint64_t>(len) >> 61U;
    msg.push_back(0x80U);
    while ((msg.size() % 128U) != 112U) msg.push_back(0U);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bitLenHi >> (i * 8)) & 0xFFU));
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bitLenLo >> (i * 8)) & 0xFFU));

    for (size_t off = 0; off < msg.size(); off += 128U) {
        uint64_t w[80] = {};
        for (int i = 0; i < 16; ++i) {
            uint64_t v = 0;
            for (int j = 0; j < 8; ++j) v = (v << 8U) | msg[off + static_cast<size_t>(i * 8 + j)];
            w[i] = v;
        }
        for (int i = 16; i < 80; ++i) {
            const uint64_t s0 = rotr64(w[i - 15], 1) ^ rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7U);
            const uint64_t s1 = rotr64(w[i - 2], 19) ^ rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6U);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint64_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 80; ++i) {
            const uint64_t S1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41);
            const uint64_t ch = (e & f) ^ ((~e) & g);
            const uint64_t t1 = hh + S1 + ch + K[i] + w[i];
            const uint64_t S0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39);
            const uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint64_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            out[i * 8 + j] = static_cast<uint8_t>((h[i] >> (56 - j * 8)) & 0xFFU);
        }
    }
}

// =========================================================================
// 2. Compact Public-Domain TweetNaCl Ed25519 Verify (Zero C-style casts)
// =========================================================================

using gf = int64_t[16];

constexpr gf kGf0 = {0};
constexpr gf kGf1 = {1};
constexpr gf kD = {0x78a3,0x1359,0x4dca,0x75eb,0xd8ab,0x4141,0x0a4d,0x0070,0xe898,0x7779,0x4079,0x8cc7,0xfe73,0x2b6f,0x6cee,0x5203};
constexpr gf kD2 = {0xf159,0x26b2,0x9b94,0xebd6,0xb156,0x8283,0x149a,0x00e0,0xd130,0xeef3,0x80f2,0x198e,0xfce7,0x56df,0xd9dc,0x2406};
constexpr gf kX = {0xd51a,0x8f25,0x2d60,0xc956,0xa7b2,0x9525,0xc760,0x692c,0xdc5c,0xfdd6,0xe231,0xc0a4,0x53fe,0xcd6e,0x36d3,0x2169};
constexpr gf kY = {0x6658,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666};
constexpr gf kI = {0xa0b0,0x4a0e,0x1b27,0xc4ee,0xe478,0xad2f,0x1806,0x2f43,0xd7a7,0x3dfb,0x0099,0x2b4d,0xdf0b,0x4fc1,0x2480,0x2b83};

constexpr uint64_t kL[32] = {
    0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x10
};

void set25519(gf r, const gf a) { for (int i = 0; i < 16; ++i) r[i] = a[i]; }

void car25519(gf o)
{
    for (int i = 0; i < 16; ++i) {
        o[i] += (1LL << 16);
        const int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}

void sel25519(gf p, gf q, int b)
{
    const int64_t c = ~(static_cast<int64_t>(b) - 1);
    for (int i = 0; i < 16; ++i) {
        const int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

void pack25519(uint8_t o[32], const gf n)
{
    gf m, t;
    for (int i = 0; i < 16; ++i) t[i] = n[i];
    car25519(t); car25519(t); car25519(t);
    for (int j = 0; j < 2; ++j) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; ++i) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        const int b = static_cast<int>((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; ++i) {
        o[2 * i] = static_cast<uint8_t>(t[i] & 0xff);
        o[2 * i + 1] = static_cast<uint8_t>((t[i] >> 8) & 0xff);
    }
}

int neq25519(const gf a, const gf b)
{
    uint8_t c[32], d[32];
    pack25519(c, a);
    pack25519(d, b);
    uint32_t diff = 0;
    for (int i = 0; i < 32; ++i) diff |= static_cast<uint32_t>(c[i] ^ d[i]);
    return diff != 0 ? 1 : 0;
}

uint8_t par25519(const gf a)
{
    uint8_t d[32];
    pack25519(d, a);
    return static_cast<uint8_t>(d[0] & 1U);
}

void unpack25519(gf o, const uint8_t n[32])
{
    for (int i = 0; i < 16; ++i) {
        o[i] = static_cast<int64_t>(n[2 * i]) + (static_cast<int64_t>(n[2 * i + 1]) << 8);
    }
    o[15] &= 0x7fff;
}

void A(gf o, const gf a, const gf b) { for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i]; }
void Z(gf o, const gf a, const gf b) { for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i]; }

void M(gf o, const gf a, const gf b)
{
    int64_t t[31] = {};
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j) t[i + j] += a[i] * b[j];
    }
    for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; ++i) o[i] = t[i];
    car25519(o); car25519(o);
}

void S(gf o, const gf a) { M(o, a, a); }

void inv25519(gf o, const gf i)
{
    gf c;
    set25519(c, i);
    for (int a = 253; a >= 0; --a) {
        S(c, c);
        if (a != 2 && a != 4) M(c, c, i);
    }
    set25519(o, c);
}

void pow2523(gf o, const gf i)
{
    gf c;
    set25519(c, i);
    for (int a = 250; a >= 0; --a) {
        S(c, c);
        if (a != 1) M(c, c, i);
    }
    set25519(o, c);
}

void addPoint(gf p[4], gf q[4])
{
    gf a, b, c, d, t, e, f, g, h;
    Z(a, p[1], p[0]); Z(t, q[1], q[0]); M(a, a, t);
    A(b, p[0], p[1]); A(t, q[0], q[1]); M(b, b, t);
    M(c, p[3], q[3]); M(c, c, kD2);
    M(d, p[2], q[2]); A(d, d, d);
    Z(e, b, a); Z(f, d, c); A(g, d, c); A(h, b, a);
    M(p[0], e, f); M(p[1], h, g); M(p[2], g, f); M(p[3], e, h);
}

void cswapPoint(gf p[4], gf q[4], uint8_t b)
{
    for (int i = 0; i < 4; ++i) sel25519(p[i], q[i], static_cast<int>(b));
}

void packPoint(uint8_t r[32], gf p[4])
{
    gf tx, ty, zi;
    inv25519(zi, p[2]);
    M(tx, p[0], zi);
    M(ty, p[1], zi);
    pack25519(r, ty);
    r[31] ^= static_cast<uint8_t>(par25519(tx) << 7U);
}

void scalarmultPoint(gf p[4], gf q[4], const uint8_t s[32])
{
    set25519(p[0], kGf0); set25519(p[1], kGf1); set25519(p[2], kGf1); set25519(p[3], kGf0);
    for (int i = 255; i >= 0; --i) {
        const uint8_t b = static_cast<uint8_t>((s[i / 8] >> (i & 7)) & 1U);
        cswapPoint(p, q, b);
        addPoint(q, p);
        addPoint(p, p);
        cswapPoint(p, q, b);
    }
}

void scalarbasePoint(gf p[4], const uint8_t s[32])
{
    gf q[4];
    set25519(q[0], kX); set25519(q[1], kY); set25519(q[2], kGf1); M(q[3], kX, kY);
    scalarmultPoint(p, q, s);
}

void modL(uint8_t r[32], int64_t x[64])
{
    for (int i = 63; i >= 32; --i) {
        int64_t carry = 0;
        for (int j = i - 32; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * static_cast<int64_t>(kL[j - (i - 32)]);
            carry = (x[j] + 128) >> 8;
            x[j] -= carry << 8;
        }
        x[i - 12] += carry;
        x[i] = 0;
    }
    int64_t carry = 0;
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - (x[31] >> 4) * static_cast<int64_t>(kL[j]);
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) x[j] -= carry * static_cast<int64_t>(kL[j]);
    for (int i = 0; i < 32; ++i) {
        x[i + 1] += x[i] >> 8;
        r[i] = static_cast<uint8_t>(x[i] & 255);
    }
}

void reduceHash(uint8_t r[64])
{
    int64_t x[64] = {};
    for (int i = 0; i < 64; ++i) x[i] = static_cast<int64_t>(r[i]);
    for (int i = 0; i < 64; ++i) r[i] = 0;
    modL(r, x);
}

bool unpackNegPoint(gf r[4], const uint8_t p[32])
{
    // Reject non-canonical y >= 2^255 - 19
    uint8_t yCheck[32];
    std::memcpy(yCheck, p, 32);
    yCheck[31] &= 0x7FU;
    static constexpr uint8_t kPBytes[32] = {
        0xed,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x7f
    };
    bool yGeP = true;
    for (int i = 31; i >= 0; --i) {
        if (yCheck[i] < kPBytes[i]) { yGeP = false; break; }
        if (yCheck[i] > kPBytes[i]) { yGeP = true; break; }
    }
    if (yGeP) return false;

    gf t, chk, num, den, den2, den4, den6;
    set25519(r[2], kGf1);
    unpack25519(r[1], p);
    S(num, r[1]);
    M(den, num, kD);
    Z(num, num, r[2]);
    A(den, r[2], den);
    S(den2, den);
    S(den4, den2);
    M(den6, den4, den2);
    M(t, den6, num);
    M(t, t, den);
    pow2523(t, t);
    M(t, t, num);
    M(t, t, den);
    M(t, t, den);
    M(r[0], t, den);

    S(chk, r[0]);
    M(chk, chk, den);
    if (neq25519(chk, num)) M(r[0], r[0], kI);
    S(chk, r[0]);
    M(chk, chk, den);
    if (neq25519(chk, num)) return false;

    if (par25519(r[0]) == static_cast<uint8_t>(p[31] >> 7U)) Z(r[0], kGf0, r[0]);
    M(r[3], r[0], r[1]);
    return true;
}

bool isScalarLessThanL(const uint8_t s[32])
{
    for (int i = 31; i >= 0; --i) {
        if (s[i] < static_cast<uint8_t>(kL[i])) return true;
        if (s[i] > static_cast<uint8_t>(kL[i])) return false;
    }
    return false;
}

// =========================================================================
// 3. Strict Base64, UTF-8, ISO-8601 UTC, Canonical JSON & Helpers
// =========================================================================

bool decodeStrictBase64(const std::string& input, size_t exactLen, size_t maxLen, std::vector<uint8_t>& out)
{
    out.clear();
    if (input.empty() || (input.size() % 4U) != 0U) return false;
    const size_t maxEncoded = ((maxLen + 2U) / 3U) * 4U;
    if (input.size() > maxEncoded) return false;

    static constexpr int8_t kDec[128] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1
    };

    out.reserve((input.size() / 4U) * 3U);
    for (size_t i = 0; i < input.size(); i += 4U) {
        int vals[4] = {};
        int pad = 0;
        for (int j = 0; j < 4; ++j) {
            const unsigned char ch = static_cast<unsigned char>(input[i + static_cast<size_t>(j)]);
            if (ch == '=') {
                if (i + 4U != input.size() || j < 2) return false;
                if (j == 2 && input[i + 3U] != '=') return false;
                vals[j] = 0;
                pad++;
            } else {
                if (ch >= 128U || kDec[ch] < 0) return false;
                vals[j] = kDec[ch];
            }
        }
        const uint32_t tri = (static_cast<uint32_t>(vals[0]) << 18U)
                           | (static_cast<uint32_t>(vals[1]) << 12U)
                           | (static_cast<uint32_t>(vals[2]) << 6U)
                           | static_cast<uint32_t>(vals[3]);
        out.push_back(static_cast<uint8_t>((tri >> 16U) & 0xFFU));
        if (pad < 2) out.push_back(static_cast<uint8_t>((tri >> 8U) & 0xFFU));
        if (pad < 1) out.push_back(static_cast<uint8_t>(tri & 0xFFU));
    }
    if (out.size() > maxLen) return false;
    if (exactLen > 0U && out.size() != exactLen) return false;

    // Canonical round-trip check
    static constexpr char kEnc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string reenc;
    reenc.reserve(((out.size() + 2U) / 3U) * 4U);
    for (size_t i = 0; i < out.size(); i += 3U) {
        const uint32_t b0 = out[i];
        const uint32_t b1 = (i + 1U < out.size()) ? out[i + 1U] : 0U;
        const uint32_t b2 = (i + 2U < out.size()) ? out[i + 2U] : 0U;
        const uint32_t tri = (b0 << 16U) | (b1 << 8U) | b2;
        reenc.push_back(kEnc[(tri >> 18U) & 0x3FU]);
        reenc.push_back(kEnc[(tri >> 12U) & 0x3FU]);
        reenc.push_back((i + 1U < out.size()) ? kEnc[(tri >> 6U) & 0x3FU] : '=');
        reenc.push_back((i + 2U < out.size()) ? kEnc[tri & 0x3FU] : '=');
    }
    return reenc == input;
}

bool isValidUtf8(const uint8_t* s, size_t len)
{
    size_t i = 0;
    while (i < len) {
        const uint8_t c = s[i];
        if (c <= 0x7FU) { i++; }
        else if ((c & 0xE0U) == 0xC0U) {
            if (i + 1U >= len || (s[i + 1U] & 0xC0U) != 0x80U) return false;
            const uint32_t cp = (static_cast<uint32_t>(c & 0x1FU) << 6U) | (s[i + 1U] & 0x3FU);
            if (cp < 0x80U) return false;
            i += 2U;
        } else if ((c & 0xF0U) == 0xE0U) {
            if (i + 2U >= len || (s[i + 1U] & 0xC0U) != 0x80U || (s[i + 2U] & 0xC0U) != 0x80U) return false;
            const uint32_t cp = (static_cast<uint32_t>(c & 0x0FU) << 12U)
                              | (static_cast<uint32_t>(s[i + 1U] & 0x3FU) << 6U)
                              | (s[i + 2U] & 0x3FU);
            if (cp < 0x800U || (cp >= 0xD800U && cp <= 0xDFFFU)) return false;
            i += 3U;
        } else if ((c & 0xF8U) == 0xF0U) {
            if (i + 3U >= len || (s[i + 1U] & 0xC0U) != 0x80U
                || (s[i + 2U] & 0xC0U) != 0x80U || (s[i + 3U] & 0xC0U) != 0x80U) return false;
            const uint32_t cp = (static_cast<uint32_t>(c & 0x07U) << 18U)
                              | (static_cast<uint32_t>(s[i + 1U] & 0x3FU) << 12U)
                              | (static_cast<uint32_t>(s[i + 2U] & 0x3FU) << 6U)
                              | (s[i + 3U] & 0x3FU);
            if (cp < 0x10000U || cp > 0x10FFFFU) return false;
            i += 4U;
        } else {
            return false;
        }
    }
    return true;
}

bool isHex64(const std::string& s)
{
    if (s.size() != 64U) return false;
    for (char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

bool isValidId(const std::string& s)
{
    if (s.empty() || s.size() > 80U) return false;
    auto isAlnum = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    };
    if (!isAlnum(s[0])) return false;
    for (char c : s) {
        if (!isAlnum(c) && c != '_' && c != '-') return false;
    }
    return true;
}

bool isPlainText(const std::string& s, size_t maxLen)
{
    if (s.size() > maxLen) return false;
    for (unsigned char c : s) {
        if (c <= 0x08U || c == 0x0BU || c == 0x0CU || (c >= 0x0EU && c <= 0x1FU)
            || c == 0x7FU || c == '<' || c == '>') {
            return false;
        }
    }
    return true;
}

// Civil calendar to days since 1970-01-01 (Howard Hinnant algorithm)
int64_t daysFromCivil(int y, unsigned m, unsigned d)
{
    y -= (m <= 2U) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153U * (m + (m > 2U ? static_cast<unsigned>(-3) : 9U)) + 2U) / 5U + d - 1U;
    const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return static_cast<int64_t>(era) * 146097LL + static_cast<int64_t>(doe) - 719468LL;
}

bool parseStrictIsoUtc(const std::string& s, int64_t& outMs)
{
    if (s.size() != 24U) return false;
    if (s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':' || s[19] != '.' || s[23] != 'Z') {
        return false;
    }
    auto parseDigits = [&](size_t pos, size_t n, int& val) -> bool {
        val = 0;
        for (size_t i = 0; i < n; ++i) {
            const char c = s[pos + i];
            if (c < '0' || c > '9') return false;
            val = val * 10 + (c - '0');
        }
        return true;
    };
    int year = 0, mon = 0, day = 0, hh = 0, mm = 0, ss = 0, ms = 0;
    if (!parseDigits(0, 4, year) || !parseDigits(5, 2, mon) || !parseDigits(8, 2, day)
        || !parseDigits(11, 2, hh) || !parseDigits(14, 2, mm) || !parseDigits(17, 2, ss) || !parseDigits(20, 3, ms)) {
        return false;
    }
    if (mon < 1 || mon > 12 || day < 1 || hh > 23 || mm > 59 || ss > 59) return false;
    static constexpr int kDaysInMon[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    const int maxDay = (mon == 2 && leap) ? 29 : kDaysInMon[mon - 1];
    if (day > maxDay) return false;
    const int64_t days = daysFromCivil(year, static_cast<unsigned>(mon), static_cast<unsigned>(day));
    outMs = ((days * 86400LL + hh * 3600LL + mm * 60LL + ss) * 1000LL) + ms;
    return true;
}

bool parseOsVersion(const std::string& s, std::vector<int>& out)
{
    out.clear();
    if (s.empty()) return false;
    size_t start = 0;
    while (start <= s.size()) {
        size_t dot = s.find('.', start);
        const std::string part = (dot == std::string::npos) ? s.substr(start) : s.substr(start, dot - start);
        if (part.empty() || part.size() > 5U) return false;
        int v = 0;
        for (char c : part) {
            if (c < '0' || c > '9') return false;
            v = v * 10 + (c - '0');
        }
        out.push_back(v);
        if (out.size() > 4U) return false;
        if (dot == std::string::npos) break;
        start = dot + 1U;
    }
    return !out.empty();
}

bool supportsOs(const std::string& actual, const std::string& minimum)
{
    std::vector<int> a, b;
    if (!parseOsVersion(actual, a) || !parseOsVersion(minimum, b)) return false;
    const size_t n = std::max(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const int av = i < a.size() ? a[i] : 0;
        const int bv = i < b.size() ? b[i] : 0;
        if (av != bv) return av > bv;
    }
    return true;
}

bool hasExactKeys(const rapidjson::Value& obj, const std::vector<std::string>& expected)
{
    if (!obj.IsObject() || obj.MemberCount() != static_cast<rapidjson::SizeType>(expected.size())) {
        return false;
    }
    for (const auto& k : expected) {
        if (!obj.HasMember(k.c_str())) return false;
    }
    return true;
}

std::string jsonEscapeString(const std::string& s)
{
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.String(s.c_str(), static_cast<rapidjson::SizeType>(s.size()));
    return std::string(sb.GetString(), sb.GetSize());
}

std::string canonicalJsonValue(const rapidjson::Value& v, const std::set<std::string>& skipTopKeys = {})
{
    if (v.IsNull()) return "null";
    if (v.IsBool()) return v.GetBool() ? "true" : "false";
    if (v.IsInt64()) return std::to_string(v.GetInt64());
    if (v.IsUint64()) return std::to_string(v.GetUint64());
    if (v.IsDouble()) {
        rapidjson::StringBuffer sb;
        rapidjson::Writer<rapidjson::StringBuffer> w(sb);
        w.Double(v.GetDouble());
        return std::string(sb.GetString(), sb.GetSize());
    }
    if (v.IsString()) return jsonEscapeString(std::string(v.GetString(), v.GetStringLength()));
    if (v.IsArray()) {
        std::string out = "[";
        for (rapidjson::SizeType i = 0; i < v.Size(); ++i) {
            if (i > 0U) out.push_back(',');
            out += canonicalJsonValue(v[i]);
        }
        out.push_back(']');
        return out;
    }
    if (v.IsObject()) {
        std::vector<std::pair<std::string, const rapidjson::Value*>> entries;
        for (auto it = v.MemberBegin(); it != v.MemberEnd(); ++it) {
            std::string key(it->name.GetString(), it->name.GetStringLength());
            if (skipTopKeys.count(key) > 0U) continue;
            entries.emplace_back(std::move(key), &it->value);
        }
        std::sort(entries.begin(), entries.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
        std::string out = "{";
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i > 0U) out.push_back(',');
            out += jsonEscapeString(entries[i].first);
            out.push_back(':');
            out += canonicalJsonValue(*entries[i].second);
        }
        out.push_back('}');
        return out;
    }
    return "null";
}

std::string urlEncodeSegment(const std::string& s)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4U) & 0xFU]);
            out.push_back(kHex[c & 0xFU]);
        }
    }
    return out;
}

int64_t currentEpochMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

struct CurlWriteCtx {
    std::string data;
    bool overflow = false;
};

size_t curlWriteCallback(char* ptr, size_t size, size_t nmemb, void* userdata)
{
    auto* ctx = static_cast<CurlWriteCtx*>(userdata);
    const size_t total = size * nmemb;
    if (ctx->data.size() + total > kMaxEnvelopeBytes) {
        ctx->overflow = true;
        return 0U;
    }
    ctx->data.append(ptr, total);
    return total;
}

bool fetchEnvelopeHttps(const std::string& url, std::string& outBody, std::string& outErr)
{
    if (url.rfind("https://haoke.org/api/client-updates/v2/", 0) != 0) {
        outErr = "UNTRUSTED_URL";
        return false;
    }
    CURL* curl = curl_easy_init();
    if (!curl) {
        outErr = "UNAVAILABLE";
        return false;
    }
    CurlWriteCtx ctx;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Accept: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, kTimeoutSec);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, kTimeoutSec);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);

    const CURLcode rc = curl_easy_perform(curl);
    long httpCode = 0L;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (ctx.overflow) {
        outErr = "ENVELOPE_TOO_LARGE";
        return false;
    }
    if (rc != CURLE_OK || httpCode != 200L) {
        outErr = (rc == CURLE_OPERATION_TIMEDOUT) ? "TIMEOUT" : "HTTP_REJECTED";
        return false;
    }
    outBody = std::move(ctx.data);
    return true;
}

// Persistent state keys in SettingModel (settings.db)
constexpr const char* kSetLastCheckAt = "HAOKE_UPD_V2_LAST_CHECK";
constexpr const char* kSetCpRev = "HAOKE_UPD_V2_CP_REV";
constexpr const char* kSetCpDig = "HAOKE_UPD_V2_CP_DIGEST";
constexpr const char* kSetCpMaxV = "HAOKE_UPD_V2_CP_MAXV";
constexpr const char* kSetIgnoredV = "HAOKE_UPD_V2_IGNORED_V";
constexpr const char* kSetPromptedV = "HAOKE_UPD_V2_PROMPTED_V";
constexpr const char* kSetSnoozedV = "HAOKE_UPD_V2_SNOOZED_V";
constexpr const char* kSetSnoozedUntil = "HAOKE_UPD_V2_SNOOZED_UNTIL";

int64_t readSettingI64(const char* key, int64_t fallback)
{
    const wxString val = SettingModel::instance().getString(key, "");
    if (val.empty()) return fallback;
    long long out = fallback;
    if (val.ToLongLong(&out)) return static_cast<int64_t>(out);
    return fallback;
}

void writeSettingI64(const char* key, int64_t v)
{
    SettingModel::instance().saveString(key, wxString::Format("%lld", static_cast<long long>(v)));
}

bool isSuppressedVersion(int vCode, int64_t nowMs)
{
    if (readSettingI64(kSetIgnoredV, -1) == vCode) return true;
    const int64_t snV = readSettingI64(kSetSnoozedV, -1);
    const int64_t snUntil = readSettingI64(kSetSnoozedUntil, 0);
    if (snV == -1 || snV == vCode) {
        if (snUntil > nowMs) return true;
        if (snV == vCode && snUntil > 0) return false;
    }
    return readSettingI64(kSetPromptedV, -1) == vCode;
}

void presentDesktopUpdateDialog(wxWindow* parent, const UpdateReleaseInfo& rel)
{
    const wxString title = tr("发现新版本 ", "Update Available ") + wxString::FromUTF8(rel.versionName);
    const std::string& notesUtf8 = mmex::isActiveChineseUI()
        ? (rel.notesZh.empty() ? rel.notesEn : rel.notesZh)
        : (rel.notesEn.empty() ? rel.notesZh : rel.notesEn);

    wxDialog dlg(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
    auto* root = new wxBoxSizer(wxVERTICAL);

    auto* hdr = new wxStaticText(&dlg, wxID_ANY,
        tr("资金管理器扩展版 发现已签名正式更新：", "A verified official release is available:")
        + " " + wxString::FromUTF8(rel.versionName));
    wxFont f = hdr->GetFont();
    f.MakeBold();
    hdr->SetFont(f);
    root->Add(hdr, 0, wxALL, 12);

    auto* notesBox = new wxTextCtrl(&dlg, wxID_ANY,
        notesUtf8.empty()
            ? tr("已通过 Ed25519 官方签名校验。点击下方按钮将使用系统浏览器打开浩科工具站对应版本页。",
                 "Verified via official Haoke Ed25519 signature. Click below to open the release page in your browser.")
            : wxString::FromUTF8(notesUtf8),
        wxDefaultPosition, dlg.FromDIP(wxSize(440, 150)),
        wxTE_MULTILINE | wxTE_READONLY | wxTE_WORDWRAP);
    root->Add(notesBox, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    auto* badge = new wxStaticText(&dlg, wxID_ANY,
        tr("安全校验：Ed25519 官方签名通过 · 仅打开浏览器页面，绝不静默下载安装",
           "Security: Ed25519 verified · Browser page only, never auto-downloads or installs"));
    badge->SetForegroundColour(wxColour(13, 148, 136));
    root->Add(badge, 0, wxLEFT | wxRIGHT | wxBOTTOM, 12);

    auto* btns = new wxBoxSizer(wxHORIZONTAL);
    auto* btnIgnore = new wxButton(&dlg, wxID_NO, tr("忽略此版本", "Ignore Version"));
    auto* btnLater = new wxButton(&dlg, wxID_CANCEL, tr("稍后提醒 (24h)", "Later (24h)"));
    auto* btnOpen = new wxButton(&dlg, wxID_OK, tr("前往浩科下载", "Open Haoke Page"));
    btnOpen->SetDefault();
    btns->Add(btnIgnore, 0, wxRIGHT, 8);
    btns->AddStretchSpacer();
    btns->Add(btnLater, 0, wxRIGHT, 8);
    btns->Add(btnOpen, 0);
    root->Add(btns, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    dlg.SetSizerAndFit(root);
    dlg.CentreOnParent();

    btnIgnore->Bind(wxEVT_BUTTON, [&dlg](wxCommandEvent&) { dlg.EndModal(wxID_NO); });
    const int ret = dlg.ShowModal();
    if (ret == wxID_OK) {
        if (currentEpochMs() < rel.expiresAtMs) {
            wxLaunchDefaultBrowser(wxString::FromUTF8(rel.pageUrl));
        }
    } else if (ret == wxID_NO) {
        writeSettingI64(kSetIgnoredV, rel.versionCode);
    } else {
        writeSettingI64(kSetSnoozedV, rel.versionCode);
        writeSettingI64(kSetSnoozedUntil, currentEpochMs() + kDayMs);
    }
}

} // namespace

// =========================================================================
// Public HaokeUpdater Methods
// =========================================================================

bool HaokeUpdater::verifyEd25519(
    const uint8_t pubKey32[32],
    const uint8_t* message,
    size_t messageLen,
    const uint8_t sig64[64])
{
    if (!pubKey32 || (!message && messageLen > 0U) || !sig64) return false;
    if (!isScalarLessThanL(sig64 + 32)) return false;

    gf p[4], q[4];
    if (!unpackNegPoint(q, pubKey32)) return false;

    // Validate R is also a valid canonical curve point
    gf rCheck[4];
    if (!unpackNegPoint(rCheck, sig64)) return false;

    std::vector<uint8_t> hashIn;
    hashIn.reserve(64U + messageLen);
    hashIn.insert(hashIn.end(), sig64, sig64 + 32);
    hashIn.insert(hashIn.end(), pubKey32, pubKey32 + 32);
    if (messageLen > 0U) {
        hashIn.insert(hashIn.end(), message, message + messageLen);
    }
    uint8_t h[64] = {};
    sha512Compute(hashIn.data(), hashIn.size(), h);
    reduceHash(h);

    scalarmultPoint(p, q, h);
    scalarbasePoint(q, sig64 + 32);
    addPoint(p, q);

    uint8_t t[32] = {};
    packPoint(t, p);
    uint32_t diff = 0;
    for (int i = 0; i < 32; ++i) diff |= static_cast<uint32_t>(t[i] ^ sig64[i]);
    return diff == 0U;
}

std::string HaokeUpdater::buildFeedUrl(const UpdateClientConfig& config)
{
    return "https://haoke.org/api/client-updates/v2/"
        + config.platform + "/" + urlEncodeSegment(config.applicationId) + "/" + config.channel;
}

UpdateClientConfig HaokeUpdater::defaultRuntimeConfig()
{
    UpdateClientConfig cfg;
    cfg.softwareId = kSoftwareId;
    cfg.applicationId = kApplicationId;
    cfg.channel = kChannel;
    cfg.publicKeys[kPinnedKeyId] = kPinnedPublicKeyBase64;
#ifdef __APPLE__
    cfg.platform = "macOS";
    cfg.identity.kind = "website";
    cfg.identity.bundleId = kApplicationId;
#else
    cfg.platform = "Windows";
    cfg.identity.kind = "authenticode";
    cfg.identity.publisher = kWinPublisher;
    cfg.identity.certificateSha256 = kWinCertSha256;
#endif
    return cfg;
}

UpdateDeviceInfo HaokeUpdater::defaultRuntimeDevice()
{
    UpdateDeviceInfo dev;
    dev.versionCode = kCurrentVersionCode;
#ifdef __APPLE__
    dev.osVersion = "14.0";
#if defined(__aarch64__) || defined(__arm64__)
    dev.architecture = "arm64";
#else
    dev.architecture = "x64";
#endif
#else
    dev.osVersion = "10.0.19041";
#if defined(_M_ARM64)
    dev.architecture = "arm64";
#elif defined(_WIN64)
    dev.architecture = "x64";
#else
    dev.architecture = "x86";
#endif
#endif
    return dev;
}

UpdateVerifyResult HaokeUpdater::verifyEnvelope(
    const std::string& envelopeJson,
    const UpdateClientConfig& config,
    const UpdateDeviceInfo& device,
    const UpdateCheckpoint* checkpoint,
    int64_t nowMs)
{
    UpdateVerifyResult res;
    auto fail = [&](const char* code) -> UpdateVerifyResult {
        res.ok = false;
        res.errorCode = code;
        return res;
    };

    if (envelopeJson.size() > kMaxEnvelopeBytes) return fail("INVALID_ENVELOPE");
    if (!isValidId(config.softwareId) || config.publicKeys.empty()) return fail("INVALID_CONFIGURATION");

    rapidjson::Document envDoc;
    envDoc.Parse(envelopeJson.c_str(), envelopeJson.size());
    if (envDoc.HasParseError() || !hasExactKeys(envDoc, {"algorithm", "keyId", "payload", "signature"})) {
        return fail("INVALID_ENVELOPE");
    }
    if (!envDoc["algorithm"].IsString() || !envDoc["keyId"].IsString()
        || !envDoc["payload"].IsString() || !envDoc["signature"].IsString()) {
        return fail("INVALID_ENVELOPE");
    }

    const std::string algo = envDoc["algorithm"].GetString();
    const std::string keyId = envDoc["keyId"].GetString();
    if (algo != "Ed25519" || config.publicKeys.find(keyId) == config.publicKeys.end()) {
        return fail("UNTRUSTED_KEY");
    }

    std::vector<uint8_t> pubKey, payloadBytes, sigBytes;
    if (!decodeStrictBase64(config.publicKeys.at(keyId), 32U, 32U, pubKey)) return fail("INVALID_BASE64");
    if (!decodeStrictBase64(envDoc["payload"].GetString(), 0U, kMaxPayloadBytes, payloadBytes)) return fail("INVALID_BASE64");
    if (!decodeStrictBase64(envDoc["signature"].GetString(), 64U, 64U, sigBytes)) return fail("INVALID_BASE64");

    if (!verifyEd25519(pubKey.data(), payloadBytes.data(), payloadBytes.size(), sigBytes.data())) {
        return fail("INVALID_SIGNATURE");
    }
    if (!isValidUtf8(payloadBytes.data(), payloadBytes.size())) return fail("INVALID_PAYLOAD");

    rapidjson::Document payloadDoc;
    payloadDoc.Parse(reinterpret_cast<const char*>(payloadBytes.data()), payloadBytes.size());
    if (payloadDoc.HasParseError() || !hasExactKeys(payloadDoc, {
            "schemaVersion", "platform", "softwareId", "applicationId", "channel",
            "identity", "revision", "issuedAt", "expiresAt", "status", "release"})) {
        return fail("INVALID_PAYLOAD");
    }

    if (!payloadDoc["schemaVersion"].IsInt() || payloadDoc["schemaVersion"].GetInt() != 2) {
        return fail("UNKNOWN_SCHEMA");
    }
    if (!payloadDoc["platform"].IsString() || payloadDoc["platform"].GetString() != config.platform
        || !payloadDoc["softwareId"].IsString() || payloadDoc["softwareId"].GetString() != config.softwareId
        || !payloadDoc["applicationId"].IsString() || payloadDoc["applicationId"].GetString() != config.applicationId
        || !payloadDoc["channel"].IsString() || payloadDoc["channel"].GetString() != config.channel) {
        return fail("IDENTITY_MISMATCH");
    }

    const auto& idObj = payloadDoc["identity"];
    if (!idObj.IsObject() || !idObj.HasMember("kind") || !idObj["kind"].IsString()) {
        return fail("INVALID_IDENTITY");
    }
    const std::string idKind = idObj["kind"].GetString();
    if (idKind != config.identity.kind) return fail("IDENTITY_MISMATCH");
    if (config.platform == "Windows") {
        if (!hasExactKeys(idObj, {"kind", "publisher", "certificateSha256"})
            || !idObj["publisher"].IsString() || !idObj["certificateSha256"].IsString()) {
            return fail("INVALID_IDENTITY");
        }
        if (idObj["publisher"].GetString() != config.identity.publisher
            || idObj["certificateSha256"].GetString() != config.identity.certificateSha256) {
            return fail("IDENTITY_MISMATCH");
        }
    } else if (config.platform == "macOS") {
        if (idKind == "website") {
            if (!hasExactKeys(idObj, {"kind", "bundleId"}) || !idObj["bundleId"].IsString()) {
                return fail("INVALID_IDENTITY");
            }
            if (idObj["bundleId"].GetString() != config.identity.bundleId) return fail("IDENTITY_MISMATCH");
        } else {
            return fail("INVALID_IDENTITY");
        }
    } else {
        return fail("INVALID_IDENTITY");
    }

    if (!payloadDoc["revision"].IsInt64() || payloadDoc["revision"].GetInt64() < 0
        || !payloadDoc["status"].IsString()) {
        return fail("INVALID_STATE");
    }
    const int64_t revision = payloadDoc["revision"].GetInt64();
    const std::string status = payloadDoc["status"].GetString();
    if (status != "none" && status != "published" && status != "withdrawn") return fail("INVALID_STATE");

    int64_t issuedMs = 0, expiresMs = 0;
    if (!payloadDoc["issuedAt"].IsString() || !payloadDoc["expiresAt"].IsString()
        || !parseStrictIsoUtc(payloadDoc["issuedAt"].GetString(), issuedMs)
        || !parseStrictIsoUtc(payloadDoc["expiresAt"].GetString(), expiresMs)) {
        return fail("INVALID_TIME");
    }
    if (issuedMs > nowMs + kClockSkewMs || expiresMs <= nowMs
        || expiresMs <= issuedMs || (expiresMs - issuedMs) > 2LL * kDayMs) {
        return fail("EXPIRED_OR_FUTURE");
    }

    int releaseVersionCode = 0;
    const auto& relVal = payloadDoc["release"];
    if (status != "published") {
        if (!relVal.IsNull()) return fail("INVALID_STATE");
        if ((status == "none" && revision != 0) || (status == "withdrawn" && revision <= 0)) {
            return fail("INVALID_STATE");
        }
        res.availability = status;
    } else {
        if (revision <= 0 || !hasExactKeys(relVal, {
                "releaseId", "softwareId", "versionCode", "versionName",
                "publishedAt", "notes", "pageUrl", "artifact"})) {
            return fail("INVALID_RELEASE");
        }
        if (!relVal["releaseId"].IsString() || !relVal["softwareId"].IsString()
            || !relVal["versionCode"].IsInt() || !relVal["versionName"].IsString()
            || !relVal["publishedAt"].IsString() || !relVal["pageUrl"].IsString()) {
            return fail("INVALID_RELEASE");
        }
        const std::string releaseId = relVal["releaseId"].GetString();
        const int vCode = relVal["versionCode"].GetInt();
        const std::string versionName = relVal["versionName"].GetString();
        if (!isValidId(releaseId) || relVal["softwareId"].GetString() != config.softwareId
            || vCode < 1 || !isPlainText(versionName, 80U) || versionName.empty()) {
            return fail("INVALID_RELEASE");
        }
        int64_t publishedMs = 0;
        if (!parseStrictIsoUtc(relVal["publishedAt"].GetString(), publishedMs)
            || publishedMs > issuedMs + kClockSkewMs) {
            return fail("INVALID_TIME");
        }
        const auto& notes = relVal["notes"];
        if (!hasExactKeys(notes, {"zh", "en"}) || !notes["zh"].IsString() || !notes["en"].IsString()) {
            return fail("INVALID_NOTES");
        }
        const std::string notesZh = notes["zh"].GetString();
        const std::string notesEn = notes["en"].GetString();
        if (!isPlainText(notesZh, 4000U) || !isPlainText(notesEn, 4000U)) return fail("INVALID_NOTES");

        const auto& art = relVal["artifact"];
        if (!hasExactKeys(art, {"distribution", "sha256", "sizeBytes", "minOS", "architectures", "actionUrl"})
            || !art["distribution"].IsString() || !art["sha256"].IsString()
            || !art["sizeBytes"].IsInt64() || !art["minOS"].IsString()
            || !art["architectures"].IsArray() || !art["actionUrl"].IsString()) {
            return fail("INVALID_ARTIFACT");
        }

        const std::string expectedPage = "https://haoke.org/software/" + urlEncodeSegment(config.softwareId)
            + "/releases/v2/" + config.platform + "/" + urlEncodeSegment(config.channel)
            + "/" + urlEncodeSegment(releaseId);
        const std::string expectedAction = "https://haoke.org/api/client-updates/v2/releases/"
            + urlEncodeSegment(config.softwareId) + "/" + config.platform + "/"
            + urlEncodeSegment(config.channel) + "/" + urlEncodeSegment(releaseId) + "/download";
        if (relVal["pageUrl"].GetString() != expectedPage || art["actionUrl"].GetString() != expectedAction) {
            return fail("UNTRUSTED_URL");
        }
        if (std::string(art["distribution"].GetString()) != "direct") return fail("DISTRIBUTION_MISMATCH");

        const std::string artSha = art["sha256"].GetString();
        const int64_t sizeBytes = art["sizeBytes"].GetInt64();
        if (!isHex64(artSha) || sizeBytes < 1LL) return fail("INVALID_ARTIFACT");

        const std::string minOs = art["minOS"].GetString();
        std::vector<int> parsedMin;
        if (!parseOsVersion(minOs, parsedMin)) return fail("INVALID_OS_VERSION");

        bool archMatch = false;
        std::set<std::string> seenArch;
        const auto& archArr = art["architectures"];
        if (archArr.Empty()) return fail("INVALID_ARCHITECTURE");
        for (rapidjson::SizeType i = 0; i < archArr.Size(); ++i) {
            if (!archArr[i].IsString()) return fail("INVALID_ARCHITECTURE");
            const std::string a = archArr[i].GetString();
            if (!seenArch.insert(a).second) return fail("INVALID_ARCHITECTURE");
            if (a == device.architecture) archMatch = true;
        }

        releaseVersionCode = vCode;
        res.hasRelease = true;
        res.release.releaseId = releaseId;
        res.release.versionCode = vCode;
        res.release.versionName = versionName;
        res.release.notesZh = notesZh;
        res.release.notesEn = notesEn;
        res.release.pageUrl = expectedPage;
        res.release.actionUrl = expectedAction;
        res.release.sha256 = artSha;
        res.release.sizeBytes = sizeBytes;
        res.release.expiresAtMs = expiresMs;

        if (vCode <= device.versionCode) {
            res.availability = "current";
        } else if (!archMatch || !supportsOs(device.osVersion, minOs)) {
            res.availability = "incompatible";
        } else {
            res.availability = "available";
        }
    }

    const std::string canonBiz = canonicalJsonValue(payloadDoc, {"issuedAt", "expiresAt"});
    const std::string digest = sha256HexBytes(
        reinterpret_cast<const uint8_t*>(canonBiz.data()), canonBiz.size());

    if (checkpoint && checkpoint->revision >= 0) {
        if (!isHex64(checkpoint->digest) || checkpoint->maxVersionCode < 0) return fail("INVALID_CHECKPOINT");
        if (revision < checkpoint->revision) return fail("REVISION_ROLLBACK");
        if (revision == checkpoint->revision && digest != checkpoint->digest) return fail("REVISION_CONTENT_CHANGED");
        if (releaseVersionCode > 0 && releaseVersionCode < checkpoint->maxVersionCode) return fail("VERSION_ROLLBACK");
    }

    res.ok = true;
    res.checkpoint.revision = revision;
    res.checkpoint.digest = digest;
    res.checkpoint.maxVersionCode = std::max(checkpoint ? checkpoint->maxVersionCode : 0, releaseVersionCode);
    return res;
}

void HaokeUpdater::cancelPendingChecks()
{
    g_generation.fetch_add(1);
}

static void launchDesktopUpdateCheck(wxWindow* parent, bool manual)
{
    if (!parent) return;
    if (g_inFlight.exchange(true)) {
        return;
    }

    const int64_t nowMs = currentEpochMs();
    const int64_t lastCheck = readSettingI64(kSetLastCheckAt, 0);
    if (!manual && lastCheck > 0 && (nowMs - lastCheck) >= 0 && (nowMs - lastCheck) < kAutoIntervalMs) {
        g_inFlight.store(false);
        return;
    }
    writeSettingI64(kSetLastCheckAt, nowMs);

    const UpdateClientConfig cfg = HaokeUpdater::defaultRuntimeConfig();
    const UpdateDeviceInfo dev = HaokeUpdater::defaultRuntimeDevice();
    UpdateCheckpoint cp;
    cp.revision = readSettingI64(kSetCpRev, -1);
    cp.digest = SettingModel::instance().getString(kSetCpDig, "").ToStdString();
    cp.maxVersionCode = static_cast<int>(readSettingI64(kSetCpMaxV, 0));
    const bool hasCp = (cp.revision >= 0 && isHex64(cp.digest));
    const int gen = g_generation.load();
    const std::string url = HaokeUpdater::buildFeedUrl(cfg);

    std::thread([parent, manual, cfg, dev, cp, hasCp, gen, url]() {
        std::string body, fetchErr;
        const bool fetched = fetchEnvelopeHttps(url, body, fetchErr);
        UpdateVerifyResult vr;
        if (fetched) {
            vr = HaokeUpdater::verifyEnvelope(body, cfg, dev, hasCp ? &cp : nullptr, currentEpochMs());
        } else {
            vr.ok = false;
            vr.errorCode = fetchErr;
        }
        g_inFlight.store(false);

        if (wxTheApp == nullptr) return;
        wxTheApp->CallAfter([parent, manual, gen, vr]() {
            if (!manual && gen != g_generation.load()) return;
            if (!vr.ok) {
                if (manual) {
                    wxMessageBox(
                        tr("暂未检测到已发布的线上更新，或网络暂不可达。",
                           "No published online update available yet, or network unavailable."),
                        tr("检查浩科版更新", "Check for Haoke Updates"),
                        wxOK | wxICON_INFORMATION, parent);
                }
                return;
            }
            writeSettingI64(kSetCpRev, vr.checkpoint.revision);
            SettingModel::instance().saveString(kSetCpDig, wxString::FromUTF8(vr.checkpoint.digest));
            writeSettingI64(kSetCpMaxV, vr.checkpoint.maxVersionCode);

            if (vr.availability == "available" && vr.hasRelease) {
                if (!manual && isSuppressedVersion(vr.release.versionCode, currentEpochMs())) {
                    return;
                }
                writeSettingI64(kSetPromptedV, vr.release.versionCode);
                writeSettingI64(kSetSnoozedV, -1);
                writeSettingI64(kSetSnoozedUntil, 0);
                presentDesktopUpdateDialog(parent, vr.release);
            } else if (manual) {
                const wxString msg = (vr.availability == "incompatible")
                    ? tr("发现新版本，但当前操作系统版本或架构暂不兼容。",
                         "A newer version exists, but is incompatible with your OS or architecture.")
                    : tr("当前已是最新正式版本（1.9.5-haoke.1）。",
                         "You are already running the latest release (1.9.5-haoke.1).");
                wxMessageBox(msg, tr("检查浩科版更新", "Check for Haoke Updates"),
                             wxOK | wxICON_INFORMATION, parent);
            }
        });
    }).detach();
}

void HaokeUpdater::checkQuietlyOnStartup(wxWindow* parent)
{
    launchDesktopUpdateCheck(parent, false);
}

void HaokeUpdater::checkManually(wxWindow* parent)
{
    launchDesktopUpdateCheck(parent, true);
}

bool HaokeUpdater::runBuiltInFixtureSelfTest(std::string* outReport)
{
    constexpr int64_t kTestNow = 1791158400000LL;
    UpdateClientConfig cfg;
    cfg.softwareId = "v2-muuqbrwg-product";
    cfg.platform = "Windows";
    cfg.applicationId = "org.haoke.v2muuqbrwg";
    cfg.channel = "stable";
    cfg.identity.kind = "authenticode";
    cfg.identity.publisher = "CN=Haoke Test";
    cfg.identity.certificateSha256 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    cfg.publicKeys["haoke-v2-isolated-test"] = "8K/areUIrRnmHuxk/2IV6E2F714KSsrFl5r71luewbc=";

    UpdateDeviceInfo dev;
    dev.versionCode = 5;
    dev.osVersion = "10.0.22631";
    dev.architecture = "x64";

    const std::string envNone = R"({"algorithm":"Ed25519","keyId":"haoke-v2-isolated-test","payload":"eyJzY2hlbWFWZXJzaW9uIjoyLCJwbGF0Zm9ybSI6IldpbmRvd3MiLCJzb2Z0d2FyZUlkIjoidjItbXV1cWJyd2ctcHJvZHVjdCIsImFwcGxpY2F0aW9uSWQiOiJvcmcuaGFva2UudjJtdXVxYnJ3ZyIsImNoYW5uZWwiOiJzdGFibGUiLCJpZGVudGl0eSI6eyJraW5kIjoiYXV0aGVudGljb2RlIiwicHVibGlzaGVyIjoiQ049SGFva2UgVGVzdCIsImNlcnRpZmljYXRlU2hhMjU2IjoiYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYSJ9LCJyZXZpc2lvbiI6MCwiaXNzdWVkQXQiOiIyMDI2LTEwLTA1VDAwOjAwOjAwLjAwMFoiLCJleHBpcmVzQXQiOiIyMDI2LTEwLTA2VDAwOjAwOjAwLjAwMFoiLCJzdGF0dXMiOiJub25lIiwicmVsZWFzZSI6bnVsbH0=","signature":"EcwP5CsLV3AZcOMrxY0aj0pogslnReTqFDEgwa+yhgqFOat6Hbz19bTsrvtQrX8ZAABur7z608gObwD2qtiKCA=="})";
    const std::string envPub = R"({"algorithm":"Ed25519","keyId":"haoke-v2-isolated-test","payload":"eyJzY2hlbWFWZXJzaW9uIjoyLCJwbGF0Zm9ybSI6IldpbmRvd3MiLCJzb2Z0d2FyZUlkIjoidjItbXV1cWJyd2ctcHJvZHVjdCIsImFwcGxpY2F0aW9uSWQiOiJvcmcuaGFva2UudjJtdXVxYnJ3ZyIsImNoYW5uZWwiOiJzdGFibGUiLCJpZGVudGl0eSI6eyJraW5kIjoiYXV0aGVudGljb2RlIiwicHVibGlzaGVyIjoiQ049SGFva2UgVGVzdCIsImNlcnRpZmljYXRlU2hhMjU2IjoiYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYSJ9LCJyZXZpc2lvbiI6MSwiaXNzdWVkQXQiOiIyMDI2LTEwLTA1VDAwOjAwOjAwLjAwMFoiLCJleHBpcmVzQXQiOiIyMDI2LTEwLTA2VDAwOjAwOjAwLjAwMFoiLCJzdGF0dXMiOiJwdWJsaXNoZWQiLCJyZWxlYXNlIjp7InJlbGVhc2VJZCI6InJlbGVhc2UtMSIsInNvZnR3YXJlSWQiOiJ2Mi1tdXVxYnJ3Zy1wcm9kdWN0IiwidmVyc2lvbkNvZGUiOjEwLCJ2ZXJzaW9uTmFtZSI6IjEuMCIsInB1Ymxpc2hlZEF0IjoiMjAyNi0xMC0wNVQwMDowMDowMC4wMDBaIiwibm90ZXMiOnsiemgiOiLpmpTnprvmtYvor5XniYjmnKwiLCJlbiI6Iklzb2xhdGVkIHRlc3QgcmVsZWFzZSJ9LCJwYWdlVXJsIjoiaHR0cHM6Ly9oYW9rZS5vcmcvc29mdHdhcmUvdjItbXV1cWJyd2ctcHJvZHVjdC9yZWxlYXNlcy92Mi9XaW5kb3dzL3N0YWJsZS9yZWxlYXNlLTEiLCJhcnRpZmFjdCI6eyJkaXN0cmlidXRpb24iOiJkaXJlY3QiLCJzaGEyNTYiOiJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiYmJiIiwic2l6ZUJ5dGVzIjoxMjM0NTYsIm1pbk9TIjoiMTAuMC4xOTA0MSIsImFyY2hpdGVjdHVyZXMiOlsieDY0Il0sImFjdGlvblVybCI6Imh0dHBzOi8vaGFva2Uub3JnL2FwaS9jbGllbnQtdXBkYXRlcy92Mi9yZWxlYXNlcy92Mi1tdXVxYnJ3Zy1wcm9kdWN0L1dpbmRvd3Mvc3RhYmxlL3JlbGVhc2UtMS9kb3dubG9hZCJ9fX0=","signature":"aGAtTFC/EF7T34XfbCcEOLv/t5I9UfJnyBMf7yJq6eOh8BayVY4RS588r3MWEdNectJxYWlXXWQCQ+DQsJcXDQ=="})";
    const std::string envWithdrawn = R"({"algorithm":"Ed25519","keyId":"haoke-v2-isolated-test","payload":"eyJzY2hlbWFWZXJzaW9uIjoyLCJwbGF0Zm9ybSI6IldpbmRvd3MiLCJzb2Z0d2FyZUlkIjoidjItbXV1cWJyd2ctcHJvZHVjdCIsImFwcGxpY2F0aW9uSWQiOiJvcmcuaGFva2UudjJtdXVxYnJ3ZyIsImNoYW5uZWwiOiJzdGFibGUiLCJpZGVudGl0eSI6eyJraW5kIjoiYXV0aGVudGljb2RlIiwicHVibGlzaGVyIjoiQ049SGFva2UgVGVzdCIsImNlcnRpZmljYXRlU2hhMjU2IjoiYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYSJ9LCJyZXZpc2lvbiI6MiwiaXNzdWVkQXQiOiIyMDI2LTEwLTA1VDAwOjAwOjAwLjAwMFoiLCJleHBpcmVzQXQiOiIyMDI2LTEwLTA2VDAwOjAwOjAwLjAwMFoiLCJzdGF0dXMiOiJ3aXRoZHJhd24iLCJyZWxlYXNlIjpudWxsfQ==","signature":"fBdXb5KKuz1sYv4Eo3wXrSyz0nYhQ1btIT78wWEV1uK/Wv7NMrkdxvRFCxfWUMQTWuJZBq6IYjsm4gwnhCXGCA=="})";

    const auto r0 = verifyEnvelope(envNone, cfg, dev, nullptr, kTestNow);
    const auto r1 = verifyEnvelope(envPub, cfg, dev, &r0.checkpoint, kTestNow);
    const auto r2 = verifyEnvelope(envWithdrawn, cfg, dev, &r1.checkpoint, kTestNow);
    const auto rRollback = verifyEnvelope(envPub, cfg, dev, &r2.checkpoint, kTestNow);

    std::string tampered = envPub;
    const size_t pos = tampered.find("aGAtTFC");
    if (pos != std::string::npos) tampered[pos + 6U] = 'D';
    const auto rTamper = verifyEnvelope(tampered, cfg, dev, nullptr, kTestNow);
    const auto rExpired = verifyEnvelope(envPub, cfg, dev, nullptr, kTestNow + 2LL * kDayMs);

    const bool pass = r0.ok && r0.availability == "none"
        && r1.ok && r1.availability == "available" && r1.hasRelease && r1.release.versionCode == 10
        && r2.ok && r2.availability == "withdrawn"
        && !rRollback.ok && rRollback.errorCode == "REVISION_ROLLBACK"
        && !rTamper.ok && rTamper.errorCode == "INVALID_SIGNATURE"
        && !rExpired.ok && rExpired.errorCode == "EXPIRED_OR_FUTURE";

    if (outReport) {
        std::ostringstream oss;
        oss << "none=" << r0.ok << "/" << r0.availability
            << " pub=" << r1.ok << "/" << r1.availability
            << " withdrawn=" << r2.ok << "/" << r2.availability
            << " rollback=" << rRollback.errorCode
            << " tamper=" << rTamper.errorCode
            << " expired=" << rExpired.errorCode;
        *outReport = oss.str();
    }
    return pass;
}

} // namespace haoke
