/*******************************************************
 Haoke Community Edition Extension - Common Helpers
 GNU GPL v2.0
 ********************************************************/

#include "HaokeCommon.h"

#include <wx/file.h>
#include <wx/image.h>
#include <wx/strconv.h>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "model/AccountModel.h"
#include "model/CategoryModel.h"
#include "model/InfoModel.h"
#include "model/PayeeModel.h"
#include "model/TrxModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace haoke
{

const char* KEY_IMPORT_RULES    = "HAOKE_IMPORT_RULES_V1";
const char* KEY_QUICK_TEMPLATES = "HAOKE_QUICK_TEMPLATES_V1";
const char* KEY_CREDIT_CARDS    = "HAOKE_CREDIT_CARDS_V1";
const char* KEY_REIMBURSE       = "HAOKE_REIMBURSE_V1";

wxString tr(const char* zhUtf8, const char* en)
{
    return wxString::FromUTF8(mmex::isActiveChineseUI() ? zhUtf8 : en);
}

namespace
{

bool isValidUtf8(const std::string& bytes)
{
    const size_t n = bytes.size();
    size_t i = 0;
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(bytes[i]);
        if (c <= 0x7F) {
            ++i;
        }
        else if ((c & 0xE0) == 0xC0) {
            if (i + 1 >= n) return false;
            const unsigned char c1 = static_cast<unsigned char>(bytes[i + 1]);
            if ((c1 & 0xC0) != 0x80 || c < 0xC2) return false;
            i += 2;
        }
        else if ((c & 0xF0) == 0xE0) {
            if (i + 2 >= n) return false;
            const unsigned char c1 = static_cast<unsigned char>(bytes[i + 1]);
            const unsigned char c2 = static_cast<unsigned char>(bytes[i + 2]);
            if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80) return false;
            if (c == 0xE0 && c1 < 0xA0) return false;
            if (c == 0xED && c1 >= 0xA0) return false;
            i += 3;
        }
        else if ((c & 0xF8) == 0xF0) {
            if (i + 3 >= n) return false;
            const unsigned char c1 = static_cast<unsigned char>(bytes[i + 1]);
            const unsigned char c2 = static_cast<unsigned char>(bytes[i + 2]);
            const unsigned char c3 = static_cast<unsigned char>(bytes[i + 3]);
            if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80 || (c3 & 0xC0) != 0x80) return false;
            if (c == 0xF0 && c1 < 0x90) return false;
            if (c > 0xF4 || (c == 0xF4 && c1 >= 0x90)) return false;
            i += 4;
        }
        else {
            return false;
        }
    }
    return true;
}

wxString decodeGb18030(const std::string& bytes)
{
    if (bytes.empty()) return wxEmptyString;
#ifdef _WIN32
    const int srcLen = static_cast<int>(bytes.size());
    int wideLen = MultiByteToWideChar(54936, 0, bytes.data(), srcLen, nullptr, 0);
    UINT cp = 54936;
    if (wideLen <= 0) {
        cp = 936;
        wideLen = MultiByteToWideChar(936, 0, bytes.data(), srcLen, nullptr, 0);
    }
    if (wideLen > 0) {
        std::wstring wstr(static_cast<size_t>(wideLen), L'\0');
        MultiByteToWideChar(cp, 0, bytes.data(), srcLen, wstr.data(), wideLen);
        return wxString(wstr);
    }
#else
    {
        wxCSConv conv("GB18030");
        if (conv.IsOk()) {
            wxString s(bytes.data(), conv, bytes.size());
            if (!s.empty()) return s;
        }
    }
    {
        wxCSConv conv("GBK");
        if (conv.IsOk()) {
            wxString s(bytes.data(), conv, bytes.size());
            if (!s.empty()) return s;
        }
    }
#endif
    return wxString::From8BitData(bytes.data(), bytes.size());
}

// Pure C++ FIPS 180-4 SHA-256
class Sha256Hasher
{
public:
    Sha256Hasher()
    {
        reset();
    }

    void reset()
    {
        m_state = {
            0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
            0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
        };
        m_bitLen = 0;
        m_bufLen = 0;
    }

    void update(const uint8_t* data, size_t len)
    {
        for (size_t i = 0; i < len; ++i) {
            m_buf[m_bufLen++] = data[i];
            if (m_bufLen == 64) {
                transform(m_buf.data());
                m_bitLen += 512;
                m_bufLen = 0;
            }
        }
    }

    std::string finalHex()
    {
        uint64_t totalBits = m_bitLen + static_cast<uint64_t>(m_bufLen) * 8ULL;
        m_buf[m_bufLen++] = 0x80u;
        if (m_bufLen > 56) {
            while (m_bufLen < 64) m_buf[m_bufLen++] = 0u;
            transform(m_buf.data());
            m_bufLen = 0;
        }
        while (m_bufLen < 56) m_buf[m_bufLen++] = 0u;
        for (int i = 7; i >= 0; --i) {
            m_buf[m_bufLen++] = static_cast<uint8_t>((totalBits >> (i * 8)) & 0xFFu);
        }
        transform(m_buf.data());

        std::ostringstream oss;
        oss << std::hex << std::setfill('0');
        for (uint32_t w : m_state) {
            oss << std::setw(8) << w;
        }
        return oss.str();
    }

private:
    static inline uint32_t rotr(uint32_t x, uint32_t n)
    {
        return (x >> n) | (x << (32u - n));
    }

    void transform(const uint8_t block[64])
    {
        static const uint32_t k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
            0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
            0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
            0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
            0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
            0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        };

        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24)
                 | (static_cast<uint32_t>(block[i * 4 + 1]) << 16)
                 | (static_cast<uint32_t>(block[i * 4 + 2]) << 8)
                 | static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = m_state[0], b = m_state[1], c = m_state[2], d = m_state[3];
        uint32_t e = m_state[4], f = m_state[5], g = m_state[6], h = m_state[7];

        for (int i = 0; i < 64; ++i) {
            const uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t t1 = h + s1 + ch + k[i] + w[i];
            const uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = s0 + maj;

            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }

        m_state[0] += a; m_state[1] += b; m_state[2] += c; m_state[3] += d;
        m_state[4] += e; m_state[5] += f; m_state[6] += g; m_state[7] += h;
    }

    std::array<uint32_t, 8> m_state{};
    std::array<uint8_t, 64> m_buf{};
    uint64_t m_bitLen = 0;
    size_t m_bufLen = 0;
};

} // namespace

bool readTextFileAutoEncoding(
    const wxString& filePath,
    wxString& outText,
    wxString* detectedEncoding)
{
    wxFile file;
    if (!file.Open(filePath, wxFile::read)) {
        return false;
    }
    const wxFileOffset sz = file.Length();
    if (sz < 0) {
        return false;
    }
    std::string raw(static_cast<size_t>(sz), '\0');
    if (sz > 0) {
        const ssize_t got = file.Read(raw.data(), static_cast<size_t>(sz));
        if (got < 0) return false;
        raw.resize(static_cast<size_t>(got));
    }

    // UTF-8 BOM
    if (raw.size() >= 3
        && static_cast<unsigned char>(raw[0]) == 0xEF
        && static_cast<unsigned char>(raw[1]) == 0xBB
        && static_cast<unsigned char>(raw[2]) == 0xBF)
    {
        outText = wxString::FromUTF8(raw.data() + 3, raw.size() - 3);
        if (detectedEncoding) *detectedEncoding = "UTF-8-BOM";
        return true;
    }

    // UTF-16 LE BOM
    if (raw.size() >= 2
        && static_cast<unsigned char>(raw[0]) == 0xFF
        && static_cast<unsigned char>(raw[1]) == 0xFE)
    {
        wxMBConvUTF16LE conv;
        outText = wxString(raw.data() + 2, conv, raw.size() - 2);
        if (detectedEncoding) *detectedEncoding = "UTF-16LE";
        return true;
    }

    if (isValidUtf8(raw)) {
        outText = wxString::FromUTF8(raw.data(), raw.size());
        if (detectedEncoding) *detectedEncoding = "UTF-8";
        return true;
    }

    outText = decodeGb18030(raw);
    if (detectedEncoding) *detectedEncoding = "GB18030";
    return true;
}

std::string sha256Bytes(const uint8_t* data, size_t len)
{
    Sha256Hasher h;
    h.update(data, len);
    return h.finalHex();
}

wxString sha256File(const wxString& filePath)
{
    wxFile file;
    if (!file.Open(filePath, wxFile::read)) {
        return wxEmptyString;
    }
    Sha256Hasher h;
    std::array<uint8_t, 65536> buf{};
    for (;;) {
        const ssize_t got = file.Read(buf.data(), buf.size());
        if (got <= 0) break;
        h.update(buf.data(), static_cast<size_t>(got));
    }
    return wxString::FromAscii(h.finalHex().c_str());
}

wxString formatFileSize(uint64_t bytes)
{
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        return wxString::Format("%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    if (bytes >= 1024ULL * 1024ULL) {
        return wxString::Format("%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    if (bytes >= 1024ULL) {
        return wxString::Format("%.1f KB", static_cast<double>(bytes) / 1024.0);
    }
    return wxString::Format("%llu B", static_cast<unsigned long long>(bytes));
}

wxString formatMoney(double amount)
{
    return wxString::Format("%.2f", amount);
}

wxString escapeSqlLiteral(const wxString& value)
{
    wxString out = value;
    out.Replace("'", "''");
    return out;
}

int64 findDefaultAccountId()
{
    const auto accounts = AccountModel::instance().find_data_a();
    for (const auto& a : accounts) {
        if (a.is_open() && a.is_favorite()) return a.m_id;
    }
    for (const auto& a : accounts) {
        if (a.is_open()) return a.m_id;
    }
    if (!accounts.empty()) return accounts.front().m_id;
    return -1;
}

int64 findAccountByHint(const wxString& hint, int64 fallbackAccountId)
{
    wxString trimmed = hint;
    trimmed.Trim(true).Trim(false);
    if (trimmed.empty()) {
        return fallbackAccountId > 0 ? fallbackAccountId : findDefaultAccountId();
    }
    const wxString lowerHint = trimmed.Lower();
    const auto accounts = AccountModel::instance().find_data_a();
    for (const auto& a : accounts) {
        if (a.m_name.Lower() == lowerHint) return a.m_id;
    }
    for (const auto& a : accounts) {
        if (a.is_open() && (a.m_name.Lower().Contains(lowerHint) || lowerHint.Contains(a.m_name.Lower()))) {
            return a.m_id;
        }
    }
    return fallbackAccountId > 0 ? fallbackAccountId : findDefaultAccountId();
}

int64 findCategoryByName(const wxString& namePath)
{
    wxString cleaned = namePath;
    cleaned.Trim(true).Trim(false);
    if (cleaned.empty()) return -1;

    const auto allMap = CategoryModel::instance().find_all_id_mFullname(false);
    const wxString lowerTarget = cleaned.Lower();
    for (const auto& kv : allMap) {
        if (kv.first.Lower() == lowerTarget) return kv.second;
    }
    // Try tail match (sub-category name or root name)
    for (const auto& kv : allMap) {
        if (kv.first.Lower().Contains(lowerTarget)) return kv.second;
    }
    return -1;
}

int64 findOrCreateCategoryByName(const wxString& namePath)
{
    wxString cleaned = namePath;
    cleaned.Trim(true).Trim(false);
    if (cleaned.empty()) return -1;

    const int64 existing = findCategoryByName(cleaned);
    if (existing > 0) return existing;

    // Split by ":" or "/" if nested
    wxString sep = cleaned.Contains(":")
        ? wxString(":")
        : (cleaned.Contains("/") ? wxString("/") : wxString());
    wxArrayString parts;
    if (sep.empty()) {
        parts.Add(cleaned);
    }
    else {
        wxStringTokenizer tk(cleaned, sep);
        while (tk.HasMoreTokens()) {
            wxString p = tk.GetNextToken();
            p.Trim(true).Trim(false);
            if (!p.empty()) parts.Add(p);
        }
    }

    int64 parentId = -1;
    for (const auto& part : parts) {
        const CategoryData* cat = CategoryModel::instance().get_key_data_n(part, parentId);
        if (cat) {
            parentId = cat->m_id;
            continue;
        }
        CategoryData newCat;
        newCat.m_id = -1;
        newCat.m_name = part;
        newCat.m_parent_id_n = parentId;
        newCat.m_active = true;
        const CategoryData* saved = CategoryModel::instance().add_data_n(newCat);
        if (!saved) return -1;
        parentId = saved->m_id;
    }
    return parentId;
}

int64 findOrCreatePayeeByName(const wxString& name, int64 defaultCategoryId)
{
    wxString cleaned = name;
    cleaned.Trim(true).Trim(false);
    if (cleaned.empty()) {
        cleaned = tr("未命名商户", "Unknown Payee");
    }

    if (const PayeeData* existing = PayeeModel::instance().get_name_data_n(cleaned)) {
        return existing->m_id;
    }

    const wxString lower = cleaned.Lower();
    const auto allPayees = PayeeModel::instance().find_data_a();
    for (const auto& p : allPayees) {
        if (p.m_name.Lower() == lower) {
            return p.m_id;
        }
    }

    PayeeData newPayee;
    newPayee.m_id = -1;
    newPayee.m_name = cleaned;
    newPayee.m_category_id_n = defaultCategoryId > 0 ? defaultCategoryId : -1;
    newPayee.m_active = true;
    const PayeeData* saved = PayeeModel::instance().add_data_n(newPayee);
    return saved ? saved->m_id : -1;
}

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
    wxString* errOut)
{
    if (accountId <= 0) {
        if (errOut) *errOut = tr("未找到可用账户，请先新建一个账户。", "No valid account found. Please create an account first.");
        return -1;
    }
    if (amount <= 0.0) {
        if (errOut) *errOut = tr("金额必须大于 0。", "Amount must be greater than 0.");
        return -1;
    }

    TrxData trx;
    TrxModel::instance().setEmptyData(trx, accountId);
    trx.m_id = -1;
    trx.m_type = trxType;
    trx.m_status = TrxStatus(TrxStatus::e_unreconciled);
    trx.m_account_id = accountId;
    trx.m_amount = std::round(amount * 100.0) / 100.0;

    if (trxType.id() == TrxType::e_transfer) {
        if (toAccountId <= 0 || toAccountId == accountId) {
            if (errOut) *errOut = tr("转账必须选择不同的目标账户。", "Transfer requires a different destination account.");
            return -1;
        }
        trx.m_to_account_id_n = toAccountId;
        trx.m_to_amount = trx.m_amount;
        trx.m_payee_id_n = -1;
        trx.m_category_id_n = categoryId > 0 ? categoryId : -1;
    }
    else {
        trx.m_to_account_id_n = -1;
        trx.m_to_amount = 0.0;
        trx.m_category_id_n = categoryId > 0 ? categoryId : -1;
        trx.m_payee_id_n = findOrCreatePayeeByName(payeeName, trx.m_category_id_n);
    }

    wxString datePart = isoDate;
    datePart.Trim(true).Trim(false);
    if (datePart.length() < 10) {
        datePart = mmDate::today().isoDate();
    }
    wxString timePart = isoTime;
    timePart.Trim(true).Trim(false);
    if (timePart.length() < 8) {
        timePart = "12:00:00";
    }
    trx.m_datetime = mmDateTime(mmDate(datePart.Left(10)), timePart.Left(8));
    trx.m_number = transNumber;
    trx.m_notes = notes;

    const TrxData* saved = TrxModel::instance().save_trx_n(trx);
    if (!saved) {
        if (errOut) *errOut = tr("写入交易记录失败。", "Failed to save transaction.");
        return -1;
    }
    return saved->m_id;
}

std::vector<ImportRule> getDefaultImportRules()
{
    auto mk = [](const char* kw, const char* catZh, const char* catEn, const char* typeKey = "") {
        ImportRule r;
        r.keyword = wxString::FromUTF8(kw);
        r.categoryName = tr(catZh, catEn);
        r.trxType = wxString::FromUTF8(typeKey);
        r.enabled = true;
        return r;
    };

    return {
        mk("美团|饿了么|瑞幸|星巴克|肯德基|麦当劳|海底捞|霸王茶姬|喜茶|奶茶|外卖|早餐|午餐|晚餐|烧烤|火锅|咖啡|restaurant|cafe|coffee|starbucks|mcdonald", "餐饮", "Food"),
        mk("滴滴|高德打车|地铁|公交|铁路12306|高铁|中石化|中石油|加油|停车|高速|航旅|机票|uber|taxi|metro|fuel|parking", "交通出行", "Automobile"),
        mk("京东|淘宝|天猫|拼多多|抖音商城|唯品会|山姆|盒马|永辉|沃尔玛|超市|便利店|7-11|全家|罗森|amazon|walmart|supermarket", "购物日用", "Shopping"),
        mk("国家电网|电费|水费|燃气|中国移动|中国联通|中国电信|话费|宽带|物业|房租|rent|utility|electric|internet", "水电居住", "Bills"),
        mk("医院|药房|药店|大药房|挂号|体检|牙科|诊所|pharmacy|hospital|clinic|medical", "医疗健康", "Healthcare"),
        mk("电影|猫眼|淘票票|爱奇艺|腾讯视频|哔哩哔哩|B站|网易云|QQ音乐|Steam|游戏|旅游|酒店|cinema|netflix|spotify|steam|hotel", "休闲娱乐", "Leisure"),
        mk("工资|薪资|奖金|绩效|年终奖|报销|分红|利息|salary|payroll|bonus|dividend", "工资收入", "Income", "Deposit")
    };
}

std::vector<ImportRule> loadImportRules()
{
    const wxString jsonStr = InfoModel::instance().getString(KEY_IMPORT_RULES, wxEmptyString);
    if (jsonStr.empty()) {
        return getDefaultImportRules();
    }

    rapidjson::Document doc;
    doc.Parse(jsonStr.utf8_str().data());
    if (doc.HasParseError() || !doc.IsArray()) {
        return getDefaultImportRules();
    }

    std::vector<ImportRule> rules;
    for (auto it = doc.Begin(); it != doc.End(); ++it) {
        if (!it->IsObject()) continue;
        ImportRule r;
        if (it->HasMember("keyword") && (*it)["keyword"].IsString())
            r.keyword = wxString::FromUTF8((*it)["keyword"].GetString());
        if (it->HasMember("categoryName") && (*it)["categoryName"].IsString())
            r.categoryName = wxString::FromUTF8((*it)["categoryName"].GetString());
        if (it->HasMember("payeeOverride") && (*it)["payeeOverride"].IsString())
            r.payeeOverride = wxString::FromUTF8((*it)["payeeOverride"].GetString());
        if (it->HasMember("accountHint") && (*it)["accountHint"].IsString())
            r.accountHint = wxString::FromUTF8((*it)["accountHint"].GetString());
        if (it->HasMember("trxType") && (*it)["trxType"].IsString())
            r.trxType = wxString::FromUTF8((*it)["trxType"].GetString());
        if (it->HasMember("enabled") && (*it)["enabled"].IsBool())
            r.enabled = (*it)["enabled"].GetBool();
        if (!r.keyword.empty()) {
            rules.push_back(std::move(r));
        }
    }
    return rules.empty() ? getDefaultImportRules() : rules;
}

bool saveImportRules(const std::vector<ImportRule>& rules)
{
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartArray();
    for (const auto& r : rules) {
        w.StartObject();
        w.Key("keyword");       w.String(r.keyword.utf8_str().data());
        w.Key("categoryName");  w.String(r.categoryName.utf8_str().data());
        w.Key("payeeOverride"); w.String(r.payeeOverride.utf8_str().data());
        w.Key("accountHint");   w.String(r.accountHint.utf8_str().data());
        w.Key("trxType");       w.String(r.trxType.utf8_str().data());
        w.Key("enabled");       w.Bool(r.enabled);
        w.EndObject();
    }
    w.EndArray();
    InfoModel::instance().saveString(KEY_IMPORT_RULES, wxString::FromUTF8(sb.GetString()));
    return true;
}

const ImportRule* matchImportRule(
    const std::vector<ImportRule>& rules,
    const wxString& textToMatch,
    const wxString& trxTypeKey)
{
    const wxString hay = textToMatch.Lower();
    if (hay.empty()) return nullptr;

    for (const auto& r : rules) {
        if (!r.enabled || r.keyword.empty()) continue;
        if (!r.trxType.empty() && !trxTypeKey.empty() && !r.trxType.IsSameAs(trxTypeKey, false)) {
            continue;
        }
        wxStringTokenizer tk(r.keyword, "|,;");
        while (tk.HasMoreTokens()) {
            wxString token = tk.GetNextToken();
            token.Trim(true).Trim(false);
            if (!token.empty() && hay.Contains(token.Lower())) {
                return &r;
            }
        }
    }
    return nullptr;
}

bool isSupportedImageExtension(const wxString& extLower)
{
    return extLower == "jpg" || extLower == "jpeg" || extLower == "png"
        || extLower == "bmp" || extLower == "webp" || extLower == "tif" || extLower == "tiff";
}

bool compressReceiptImage(
    const wxString& srcPath,
    const wxString& dstPath,
    int maxDimension,
    int jpegQuality,
    uint64_t* outSrcBytes,
    uint64_t* outDstBytes,
    wxString* errOut)
{
    if (!wxFileExists(srcPath)) {
        if (errOut) *errOut = tr("源图片文件不存在。", "Source image file does not exist.");
        return false;
    }

    const wxULongLong srcSz = wxFileName::GetSize(srcPath);
    if (outSrcBytes) {
        *outSrcBytes = (srcSz != wxInvalidSize) ? static_cast<uint64_t>(srcSz.GetValue()) : 0ULL;
    }

    wxImage img;
    {
        wxLogNull suppressLogs;
        if (!img.LoadFile(srcPath, wxBITMAP_TYPE_ANY) || !img.IsOk()) {
            if (errOut) *errOut = tr("无法解码源图片。", "Failed to decode source image.");
            return false;
        }
    }

    const int origW = img.GetWidth();
    const int origH = img.GetHeight();
    if (maxDimension > 0 && (origW > maxDimension || origH > maxDimension)) {
        double scale = static_cast<double>(maxDimension) / static_cast<double>(std::max(origW, origH));
        int newW = std::max(1, static_cast<int>(std::round(origW * scale)));
        int newH = std::max(1, static_cast<int>(std::round(origH * scale)));
        img.Rescale(newW, newH, wxIMAGE_QUALITY_HIGH);
    }

    // Flatten alpha onto white background before JPEG save
    if (img.HasAlpha()) {
        img.ConvertAlphaToMask();
    }

    wxString dstDir = wxPathOnly(dstPath);
    if (!dstDir.empty() && !wxDirExists(dstDir)) {
        wxFileName::Mkdir(dstDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    }

    img.SetOption(wxIMAGE_OPTION_QUALITY, std::clamp(jpegQuality, 40, 95));
    if (!img.SaveFile(dstPath, wxBITMAP_TYPE_JPEG)) {
        if (errOut) *errOut = tr("保存压缩图片失败。", "Failed to save compressed JPEG image.");
        return false;
    }

    const wxULongLong dstSz = wxFileName::GetSize(dstPath);
    if (outDstBytes) {
        *outDstBytes = (dstSz != wxInvalidSize) ? static_cast<uint64_t>(dstSz.GetValue()) : 0ULL;
    }
    return true;
}

} // namespace haoke
