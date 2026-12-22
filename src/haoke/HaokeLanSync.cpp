/*******************************************************
 Haoke Community Edition Extension - Feature 2
 Cross-Platform LAN Direct Sync HTTP/UDP Server (Zero Cloud)
 GNU GPL v2.0
 ********************************************************/

#include "HaokeLanSync.h"
#include "HaokeCommon.h"
#include "HaokeSnapshotManager.h"

#include "model/AccountModel.h"
#include "model/CategoryModel.h"
#include "model/PayeeModel.h"
#include "model/TrxModel.h"

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/uri.h>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace haoke
{

namespace
{

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
void closeSocket(SocketHandle s)
{
    if (s != INVALID_SOCKET) closesocket(s);
}
struct WinSockInit
{
    WinSockInit()
    {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    ~WinSockInit()
    {
        WSACleanup();
    }
};
void ensureSocketsInitialized()
{
    static WinSockInit init;
    (void)init;
}
#else
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;
void closeSocket(SocketHandle s)
{
    if (s >= 0) close(s);
}
void ensureSocketsInitialized() {}
#endif

bool isPrivateLanIpv4(const std::string& ip)
{
    if (ip.rfind("192.168.", 0) == 0) return true;
    if (ip.rfind("10.", 0) == 0) return true;
    if (ip.rfind("172.", 0) == 0) {
        const size_t dot2 = ip.find('.', 4);
        if (dot2 != std::string::npos) {
            const int second = std::atoi(ip.substr(4, dot2 - 4).c_str());
            return second >= 16 && second <= 31;
        }
    }
    return false;
}

int scoreIpv4(const std::string& ip, const std::string& adapterHint)
{
    if (ip.rfind("127.", 0) == 0 || ip.rfind("169.254.", 0) == 0 || ip == "0.0.0.0") return -100;
    int score = 0;
    if (ip.rfind("192.168.", 0) == 0) score += 50;
    else if (ip.rfind("10.", 0) == 0) score += 40;
    else if (isPrivateLanIpv4(ip)) score += 30;
    else score += 10;

    std::string low = adapterHint;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (low.find("virtual") != std::string::npos || low.find("vmware") != std::string::npos
        || low.find("vbox") != std::string::npos || low.find("hyper-v") != std::string::npos
        || low.find("docker") != std::string::npos || low.find("wsl") != std::string::npos
        || low.find("tailscale") != std::string::npos || low.find("zerotier") != std::string::npos
        || low.find("utun") != std::string::npos || low.find("bridge") != std::string::npos) {
        score -= 35;
    }
    return score;
}

bool sendAll(SocketHandle sock, const char* data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        const int chunk = static_cast<int>(std::min<size_t>(len - sent, 65536));
        const int n = static_cast<int>(send(sock, data + sent, chunk, 0));
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

void sendJsonResponse(SocketHandle sock, int status, const char* statusText, const std::string& body)
{
    std::ostringstream oss;
    oss << "HTTP/1.1 " << status << " " << statusText << "\r\n"
        << "Content-Type: application/json; charset=utf-8\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Connection: close\r\n\r\n"
        << body;
    const std::string payload = oss.str();
    sendAll(sock, payload.data(), payload.size());
}

std::string jsonError(const wxString& msg)
{
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("ok");    w.Bool(false);
    w.Key("error"); w.String(msg.utf8_str().data());
    w.EndObject();
    return std::string(sb.GetString(), sb.GetSize());
}

std::string toLowerAscii(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string trimAscii(const std::string& s)
{
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

std::string urlEncodeSimple(const std::string& in)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : in) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        }
        else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0xF]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

wxString makeMergeFp(const wxString& isoDate, const wxString& code, double amt, const wxString& payee, const wxString& num)
{
    const long long cents = static_cast<long long>(std::llround(amt * 100.0));
    return wxString::Format("%s|%s|%lld|%s|%s", isoDate.Left(10), code.Lower(), cents, payee.Lower(), num.Lower());
}

} // namespace

struct HaokeLanSyncServer::Impl
{
    SocketHandle httpListenSock = kInvalidSocket;
    SocketHandle udpSock = kInvalidSocket;
    std::thread  httpThread;
    std::thread  udpThread;
    LanSyncCallbacks callbacks;
    mutable std::mutex stateMutex;
    wxString hostIp;
    wxString pin;
    wxString dbName;

    void log(const wxString& msg)
    {
        if (callbacks.onLog) {
            if (wxTheApp) {
                wxTheApp->CallAfter([cb = callbacks.onLog, msg]() {
                    cb(msg);
                });
            }
        }
    }

    void handleClient(SocketHandle clientSock, const std::atomic<bool>& runningFlag)
    {
        // Set 15s socket receive timeout
#ifdef _WIN32
        DWORD timeoutMs = 15000;
        setsockopt(clientSock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
        setsockopt(clientSock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
#else
        timeval tv{};
        tv.tv_sec = 15;
        tv.tv_usec = 0;
        setsockopt(clientSock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(clientSock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif

        std::string buf;
        buf.reserve(4096);
        size_t headerEnd = std::string::npos;
        char chunk[4096];
        while (runningFlag.load() && buf.size() < 65536) {
            const int n = static_cast<int>(recv(clientSock, chunk, sizeof(chunk), 0));
            if (n <= 0) break;
            buf.append(chunk, static_cast<size_t>(n));
            headerEnd = buf.find("\r\n\r\n");
            if (headerEnd != std::string::npos) break;
        }
        if (headerEnd == std::string::npos) {
            closeSocket(clientSock);
            return;
        }

        const std::string headerPart = buf.substr(0, headerEnd);
        const std::string leftoverBody = buf.substr(headerEnd + 4);

        std::istringstream iss(headerPart);
        std::string requestLine;
        std::getline(iss, requestLine);
        std::istringstream rl(requestLine);
        std::string method, path, httpVer;
        rl >> method >> path >> httpVer;

        // Strip query string if present
        const size_t qpos = path.find('?');
        if (qpos != std::string::npos) path = path.substr(0, qpos);

        std::map<std::string, std::string> headers;
        std::string line;
        while (std::getline(iss, line)) {
            const size_t colon = line.find(':');
            if (colon != std::string::npos) {
                headers[toLowerAscii(trimAscii(line.substr(0, colon)))] = trimAscii(line.substr(colon + 1));
            }
        }

        if (method == "GET" && path == "/api/ping") {
            sendJsonResponse(clientSock, 200, "OK", "{\"ok\":true,\"service\":\"haoke-mmex-sync\",\"protocolVersion\":1}");
            closeSocket(clientSock);
            return;
        }

        // Verify PIN header for all authenticated endpoints
        std::string expectedPin;
        {
            std::lock_guard<std::mutex> lk(stateMutex);
            expectedPin = pin.ToStdString();
        }
        const auto pinIt = headers.find("x-haoke-pin");
        if (pinIt == headers.end() || pinIt->second != expectedPin) {
            log(tr("拒绝未授权局域网请求（配对码不匹配）。", "Rejected unauthorized LAN request (PIN mismatch)."));
            sendJsonResponse(clientSock, 403, "Forbidden", jsonError(tr("配对码无效或已过期。", "Invalid or expired pairing PIN.")));
            closeSocket(clientSock);
            return;
        }

        if (method == "GET" && (path == "/api/info" || path == "/api/download")) {
            struct ExportResult
            {
                bool ok = false;
                wxString tempFile;
                wxString dbNameOut;
                int64 trxCount = 0;
                bool encrypted = false;
                wxString err;
            };
            auto prom = std::make_shared<std::promise<ExportResult>>();
            auto fut = prom->get_future();

            if (!wxTheApp || !callbacks.exportSnapshot) {
                sendJsonResponse(clientSock, 500, "Internal Server Error", jsonError(tr("桌面端回调未就绪。", "Desktop callback unavailable.")));
                closeSocket(clientSock);
                return;
            }

            wxTheApp->CallAfter([cb = callbacks.exportSnapshot, prom]() {
                ExportResult r;
                r.ok = cb(r.tempFile, r.dbNameOut, r.trxCount, r.encrypted, r.err);
                prom->set_value(std::move(r));
            });

            if (fut.wait_for(std::chrono::seconds(20)) != std::future_status::ready) {
                sendJsonResponse(clientSock, 504, "Gateway Timeout", jsonError(tr("桌面端导出快照超时。", "Snapshot export timed out.")));
                closeSocket(clientSock);
                return;
            }
            const ExportResult exp = fut.get();
            if (!exp.ok || !wxFileExists(exp.tempFile)) {
                sendJsonResponse(clientSock, 500, "Internal Server Error", jsonError(exp.err.empty() ? tr("导出账本失败。", "Failed to export database.") : exp.err));
                closeSocket(clientSock);
                return;
            }

            const wxULongLong fileSz = wxFileName::GetSize(exp.tempFile);
            const uint64_t sizeBytes = (fileSz != wxInvalidSize) ? static_cast<uint64_t>(fileSz.GetValue()) : 0ULL;
            const wxString hashHex = sha256File(exp.tempFile);

            if (path == "/api/info") {
                rapidjson::StringBuffer sb;
                rapidjson::Writer<rapidjson::StringBuffer> w(sb);
                w.StartObject();
                w.Key("ok");              w.Bool(true);
                w.Key("dbName");          w.String(exp.dbNameOut.utf8_str().data());
                w.Key("sizeBytes");       w.Uint64(sizeBytes);
                w.Key("sha256");          w.String(hashHex.utf8_str().data());
                w.Key("trxCount");        w.Int64(exp.trxCount.GetValue());
                w.Key("encrypted");       w.Bool(exp.encrypted);
                w.Key("protocolVersion"); w.Int(1);
                w.EndObject();
                sendJsonResponse(clientSock, 200, "OK", std::string(sb.GetString(), sb.GetSize()));
                log(tr("手机端查询账本信息成功。", "Mobile device fetched database info."));
            }
            else {
                std::ostringstream oss;
                oss << "HTTP/1.1 200 OK\r\n"
                    << "Content-Type: application/octet-stream\r\n"
                    << "Content-Length: " << sizeBytes << "\r\n"
                    << "X-Content-SHA256: " << hashHex.ToStdString() << "\r\n"
                    << "Connection: close\r\n\r\n";
                const std::string hdrStr = oss.str();
                if (sendAll(clientSock, hdrStr.data(), hdrStr.size())) {
                    wxFile f;
                    if (f.Open(exp.tempFile, wxFile::read)) {
                        std::vector<char> ioBuf(65536);
                        for (;;) {
                            const ssize_t got = f.Read(ioBuf.data(), ioBuf.size());
                            if (got <= 0) break;
                            if (!sendAll(clientSock, ioBuf.data(), static_cast<size_t>(got))) break;
                        }
                    }
                }
                log(wxString::Format(tr("已向手机端下发账本（%s）。", "Sent database snapshot to mobile (%s)."), formatFileSize(sizeBytes)));
            }

            wxRemoveFile(exp.tempFile);
            closeSocket(clientSock);
            return;
        }

        if (method == "POST" && (path == "/api/upload" || path == "/api/merge")) {
            size_t contentLen = 0;
            const auto clIt = headers.find("content-length");
            if (clIt != headers.end()) {
                contentLen = static_cast<size_t>(std::strtoull(clIt->second.c_str(), nullptr, 10));
            }
            if (contentLen == 0 || contentLen > 256ULL * 1024ULL * 1024ULL) {
                sendJsonResponse(clientSock, 400, "Bad Request", jsonError(tr("上传文件大小无效。", "Invalid upload payload size.")));
                closeSocket(clientSock);
                return;
            }

            const wxString tempPath = wxFileName::CreateTempFileName("haoke_sync_in_");
            wxFile outFile;
            if (!outFile.Create(tempPath, true)) {
                sendJsonResponse(clientSock, 500, "Internal Server Error", jsonError(tr("无法创建临时接收文件。", "Failed to create temporary file.")));
                closeSocket(clientSock);
                return;
            }

            size_t received = 0;
            if (!leftoverBody.empty()) {
                const size_t toWrite = std::min(leftoverBody.size(), contentLen);
                outFile.Write(leftoverBody.data(), toWrite);
                received += toWrite;
            }
            std::vector<char> ioBuf(65536);
            while (received < contentLen && runningFlag.load()) {
                const int want = static_cast<int>(std::min<size_t>(ioBuf.size(), contentLen - received));
                const int n = static_cast<int>(recv(clientSock, ioBuf.data(), want, 0));
                if (n <= 0) break;
                outFile.Write(ioBuf.data(), static_cast<size_t>(n));
                received += static_cast<size_t>(n);
            }
            outFile.Close();

            if (received != contentLen) {
                wxRemoveFile(tempPath);
                sendJsonResponse(clientSock, 400, "Bad Request", jsonError(tr("网络中断，接收数据不完整。", "Incomplete upload stream.")));
                closeSocket(clientSock);
                return;
            }

            // Optional SHA-256 verification
            const auto shaIt = headers.find("x-content-sha256");
            if (shaIt != headers.end() && !shaIt->second.empty()) {
                const wxString actual = sha256File(tempPath);
                if (!actual.IsSameAs(wxString::FromAscii(shaIt->second.c_str()), false)) {
                    wxRemoveFile(tempPath);
                    sendJsonResponse(clientSock, 400, "Bad Request", jsonError(tr("SHA-256 校验失败，已拒绝写入。", "SHA-256 checksum mismatch.")));
                    closeSocket(clientSock);
                    return;
                }
            }

            if (path == "/api/upload") {
                struct ReplaceRes { bool ok = false; wxString err; };
                auto prom = std::make_shared<std::promise<ReplaceRes>>();
                auto fut = prom->get_future();
                wxTheApp->CallAfter([cb = callbacks.replaceDatabase, tempPath, prom]() {
                    ReplaceRes r;
                    if (cb) r.ok = cb(tempPath, r.err);
                    prom->set_value(std::move(r));
                });
                if (fut.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
                    wxRemoveFile(tempPath);
                    sendJsonResponse(clientSock, 504, "Gateway Timeout", jsonError(tr("桌面端重载账本超时。", "Desktop reload timed out.")));
                    closeSocket(clientSock);
                    return;
                }
                const ReplaceRes res = fut.get();
                wxRemoveFile(tempPath);
                if (!res.ok) {
                    sendJsonResponse(clientSock, 400, "Bad Request", jsonError(res.err));
                }
                else {
                    sendJsonResponse(clientSock, 200, "OK", "{\"ok\":true,\"mode\":\"replace\"}");
                    log(tr("已接收手机端账本并完成覆盖同步（旧账本已自动快照）。", "Replaced desktop database from mobile (previous DB auto-snapshotted)."));
                }
            }
            else {
                struct MergeRes { bool ok = false; int merged = 0; int skipped = 0; wxString err; };
                auto prom = std::make_shared<std::promise<MergeRes>>();
                auto fut = prom->get_future();
                wxTheApp->CallAfter([cb = callbacks.mergeDatabase, tempPath, prom]() {
                    MergeRes r;
                    if (cb) r.ok = cb(tempPath, r.merged, r.skipped, r.err);
                    prom->set_value(std::move(r));
                });
                if (fut.wait_for(std::chrono::seconds(45)) != std::future_status::ready) {
                    wxRemoveFile(tempPath);
                    sendJsonResponse(clientSock, 504, "Gateway Timeout", jsonError(tr("桌面端合并交易超时。", "Desktop merge timed out.")));
                    closeSocket(clientSock);
                    return;
                }
                const MergeRes res = fut.get();
                wxRemoveFile(tempPath);
                if (!res.ok) {
                    sendJsonResponse(clientSock, 400, "Bad Request", jsonError(res.err));
                }
                else {
                    rapidjson::StringBuffer sb;
                    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
                    w.StartObject();
                    w.Key("ok");                 w.Bool(true);
                    w.Key("mode");               w.String("merge");
                    w.Key("mergedTransactions"); w.Int(res.merged);
                    w.Key("skippedDuplicates");  w.Int(res.skipped);
                    w.EndObject();
                    sendJsonResponse(clientSock, 200, "OK", std::string(sb.GetString(), sb.GetSize()));
                    log(wxString::Format(
                        tr("智能增量合并完成：新增 %d 笔交易，跳过重复 %d 笔。", "Smart merge complete: +%d new transactions, %d duplicates skipped."),
                        res.merged, res.skipped
                    ));
                }
            }
            closeSocket(clientSock);
            return;
        }

        sendJsonResponse(clientSock, 404, "Not Found", jsonError("Not Found"));
        closeSocket(clientSock);
    }
};

HaokeLanSyncServer::HaokeLanSyncServer()
    : m_impl(std::make_unique<Impl>())
{
}

HaokeLanSyncServer::~HaokeLanSyncServer()
{
    stop();
}

std::vector<wxString> HaokeLanSyncServer::detectLocalLanAddresses()
{
    ensureSocketsInitialized();
    std::vector<std::pair<int, std::string>> candidates;

#ifdef _WIN32
    ULONG bufLen = 16384;
    std::vector<uint8_t> buf(bufLen);
    ULONG ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                     nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &bufLen);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        buf.resize(bufLen);
        ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                   nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &bufLen);
    }
    if (ret == NO_ERROR) {
        for (PIP_ADAPTER_ADDRESSES cur = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); cur != nullptr; cur = cur->Next) {
            if (cur->OperStatus != IfOperStatusUp) continue;
            if (cur->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            std::string desc = cur->FriendlyName ? wxString(cur->FriendlyName).ToStdString() : "";
            for (PIP_ADAPTER_UNICAST_ADDRESS ua = cur->FirstUnicastAddress; ua != nullptr; ua = ua->Next) {
                if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
                char ipBuf[INET_ADDRSTRLEN] = {};
                const auto* sin = reinterpret_cast<const sockaddr_in*>(ua->Address.lpSockaddr);
                if (inet_ntop(AF_INET, &sin->sin_addr, ipBuf, sizeof(ipBuf))) {
                    std::string ip(ipBuf);
                    const int sc = scoreIpv4(ip, desc);
                    if (sc > -50) candidates.emplace_back(sc, ip);
                }
            }
        }
    }
#else
    ifaddrs* ifaList = nullptr;
    if (getifaddrs(&ifaList) == 0 && ifaList) {
        for (ifaddrs* ifa = ifaList; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            char ipBuf[INET_ADDRSTRLEN] = {};
            const auto* sin = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
            if (inet_ntop(AF_INET, &sin->sin_addr, ipBuf, sizeof(ipBuf))) {
                std::string ip(ipBuf);
                std::string name = ifa->ifa_name ? std::string(ifa->ifa_name) : "";
                const int sc = scoreIpv4(ip, name);
                if (sc > -50) candidates.emplace_back(sc, ip);
            }
        }
        freeifaddrs(ifaList);
    }
#endif

    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.first > b.first;
    });

    std::vector<wxString> out;
    std::set<std::string> seen;
    for (const auto& kv : candidates) {
        if (seen.insert(kv.second).second) {
            out.push_back(wxString::FromAscii(kv.second.c_str()));
        }
    }
    if (out.empty()) out.push_back("127.0.0.1");
    return out;
}

wxString HaokeLanSyncServer::generatePin6()
{
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(100000, 999999);
    return wxString::Format("%06d", dist(gen));
}

MergeStats HaokeLanSyncServer::mergeExternalDatabaseIntoCurrent(
    wxSQLite3Database* currentDb,
    const wxString& currentDbPath,
    const wxString& incomingDbPath)
{
    MergeStats stats;
    if (!currentDb || !currentDb->IsOpen()) {
        stats.error = tr("当前没有打开的账本。", "No database is currently open.");
        return stats;
    }

    wxString verifyErr;
    if (!HaokeSnapshotManager::verifySqliteFile(incomingDbPath, false, &verifyErr)) {
        stats.error = verifyErr;
        return stats;
    }

    // Automatic snapshot before merging mobile transactions
    HaokeSnapshotManager::createSnapshot(
        currentDb, currentDbPath,
        tr("局域网增量合并前自动快照", "Auto snapshot before LAN smart merge")
    );

    // Build existing dedup set
    std::set<wxString> existingFps;
    std::set<wxString> existingNumbers;
    for (const auto& t : TrxModel::instance().find_data_a(TrxModel::WHERE_IS_VALID(true))) {
        if (!t.m_number.empty()) existingNumbers.insert(t.m_number.Lower());
        const wxString pName = t.is_transfer()
            ? AccountModel::instance().get_id_name(t.m_to_account_id_n)
            : PayeeModel::instance().get_id_name(t.m_payee_id_n);
        existingFps.insert(makeMergeFp(t.m_isoDate(), t.m_type.key(), t.m_amount, pName, t.m_number));
    }

    try {
        wxSQLite3Database srcDb;
        srcDb.Open(incomingDbPath, wxEmptyString, WXSQLITE_OPEN_READONLY);

        // Read source account/payee/category lookup maps
        std::map<int64, wxString> srcAccounts;
        {
            wxSQLite3ResultSet rs = srcDb.ExecuteQuery("SELECT ACCOUNTID, ACCOUNTNAME FROM ACCOUNTLIST_V1;");
            while (rs.NextRow()) {
                srcAccounts[rs.GetInt64(0)] = rs.GetAsString(1);
            }
            rs.Finalize();
        }

        std::map<int64, wxString> srcPayees;
        {
            wxSQLite3ResultSet rs = srcDb.ExecuteQuery("SELECT PAYEEID, PAYEENAME FROM PAYEE_V1;");
            while (rs.NextRow()) {
                srcPayees[rs.GetInt64(0)] = rs.GetAsString(1);
            }
            rs.Finalize();
        }

        std::map<int64, wxString> srcCategories;
        {
            wxSQLite3ResultSet rs = srcDb.ExecuteQuery("SELECT CATEGID, CATEGNAME FROM CATEGORY_V1;");
            while (rs.NextRow()) {
                srcCategories[rs.GetInt64(0)] = rs.GetAsString(1);
            }
            rs.Finalize();
        }

        const int64 fallbackAcctId = findDefaultAccountId();
        wxSQLite3ResultSet rs = srcDb.ExecuteQuery(
            "SELECT ACCOUNTID, TOACCOUNTID, PAYEEID, TRANSCODE, TRANSAMOUNT, TOTRANSAMOUNT, "
            "STATUS, TRANSACTIONNUMBER, NOTES, CATEGID, TRANSDATE "
            "FROM CHECKINGACCOUNT_V1 "
            "WHERE (DELETEDTIME IS NULL OR DELETEDTIME = '') AND (STATUS IS NULL OR STATUS <> 'V');"
        );

        TrxModel::instance().db_savepoint();
        while (rs.NextRow()) {
            const int64 srcAcctId   = rs.GetInt64(0);
            const int64 srcToAcctId = rs.IsNull(1) ? int64(-1) : rs.GetInt64(1);
            const int64 srcPayeeId  = rs.IsNull(2) ? int64(-1) : rs.GetInt64(2);
            const wxString code     = rs.GetAsString(3);
            const double amount     = rs.GetDouble(4);
            const wxString transNum = rs.GetAsString(7);
            const wxString notes    = rs.GetAsString(8);
            const int64 srcCatId    = rs.IsNull(9) ? int64(-1) : rs.GetInt64(9);
            const wxString transDt  = rs.GetAsString(10);

            if (amount <= 0.0 || transDt.length() < 10) continue;

            const TrxType ttype(code);
            const wxString isoDate = transDt.Left(10);
            const wxString isoTime = (transDt.length() >= 19) ? transDt.Mid(11, 8) : wxString("12:00:00");

            const wxString payeeName = (ttype.id() == TrxType::e_transfer)
                ? (srcAccounts.count(srcToAcctId) ? srcAccounts[srcToAcctId] : wxEmptyString)
                : (srcPayees.count(srcPayeeId) ? srcPayees[srcPayeeId] : wxEmptyString);

            const wxString fp = makeMergeFp(isoDate, ttype.key(), amount, payeeName, transNum);
            if ((!transNum.empty() && existingNumbers.count(transNum.Lower())) || existingFps.count(fp)) {
                stats.skippedDuplicates++;
                continue;
            }

            const wxString acctName = srcAccounts.count(srcAcctId) ? srcAccounts[srcAcctId] : wxEmptyString;
            const int64 dstAcctId = findAccountByHint(acctName, fallbackAcctId);
            int64 dstToAcctId = -1;
            if (ttype.id() == TrxType::e_transfer) {
                const wxString toName = srcAccounts.count(srcToAcctId) ? srcAccounts[srcToAcctId] : wxEmptyString;
                dstToAcctId = findAccountByHint(toName, -1);
                if (dstToAcctId <= 0 || dstToAcctId == dstAcctId) {
                    stats.skippedDuplicates++;
                    continue;
                }
            }

            int64 dstCatId = -1;
            if (srcCatId > 0 && srcCategories.count(srcCatId)) {
                dstCatId = findOrCreateCategoryByName(srcCategories[srcCatId]);
            }

            if (createStandardTransaction(dstAcctId, dstToAcctId, ttype, amount,
                                          isoDate, isoTime, payeeName, dstCatId, transNum, notes) > 0) {
                stats.mergedTransactions++;
                existingFps.insert(fp);
                if (!transNum.empty()) existingNumbers.insert(transNum.Lower());
            }
        }
        TrxModel::instance().db_release_savepoint();
        rs.Finalize();
        srcDb.Close();
        stats.ok = true;
    }
    catch (const wxSQLite3Exception& e) {
        stats.ok = false;
        stats.error = tr("合并账本失败：", "Failed to merge database: ") + e.GetMessage();
    }
    return stats;
}

bool HaokeLanSyncServer::start(
    const wxString& dbDisplayName,
    uint16_t preferredPort,
    LanSyncCallbacks callbacks,
    wxString* errOut)
{
    stop();
    ensureSocketsInitialized();

    SocketHandle listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == kInvalidSocket) {
        if (errOut) *errOut = tr("无法创建局域网监听套接字。", "Failed to create TCP listening socket.");
        return false;
    }

    int opt = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    uint16_t boundPort = 0;
    for (uint16_t p = preferredPort; p <= static_cast<uint16_t>(preferredPort + 15); ++p) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(p);
        if (bind(listenSock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) {
            boundPort = p;
            break;
        }
    }
    if (boundPort == 0 || listen(listenSock, 8) != 0) {
        closeSocket(listenSock);
        if (errOut) *errOut = tr("局域网端口绑定失败，请检查防火墙或换端口。", "Failed to bind LAN sync port.");
        return false;
    }

    const auto ips = detectLocalLanAddresses();
    {
        std::lock_guard<std::mutex> lk(m_impl->stateMutex);
        m_impl->httpListenSock = listenSock;
        m_impl->callbacks = std::move(callbacks);
        m_impl->hostIp = ips.empty() ? wxString("127.0.0.1") : ips.front();
        m_impl->pin = generatePin6();
        m_impl->dbName = dbDisplayName;
    }
    m_port.store(boundPort);
    m_running.store(true);

    // HTTP accept loop thread
    m_impl->httpThread = std::thread([this]() {
        while (m_running.load()) {
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(m_impl->httpListenSock, &readSet);
            timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 300000;
            const int ready = select(static_cast<int>(m_impl->httpListenSock) + 1, &readSet, nullptr, nullptr, &tv);
            if (ready <= 0) continue;

            sockaddr_in clientAddr{};
#ifdef _WIN32
            int addrLen = sizeof(clientAddr);
#else
            socklen_t addrLen = sizeof(clientAddr);
#endif
            SocketHandle clientSock = accept(m_impl->httpListenSock, reinterpret_cast<sockaddr*>(&clientAddr), &addrLen);
            if (clientSock == kInvalidSocket) continue;

            std::thread(&Impl::handleClient, m_impl.get(), clientSock, std::cref(m_running)).detach();
        }
    });

    // UDP LAN discovery responder + beacon thread (never includes PIN!)
    m_impl->udpThread = std::thread([this]() {
        SocketHandle uSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (uSock == kInvalidSocket) return;
        m_impl->udpSock = uSock;

        int yes = 1;
        setsockopt(uSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
        setsockopt(uSock, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));

        sockaddr_in bindAddr{};
        bindAddr.sin_family = AF_INET;
        bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
        bindAddr.sin_port = htons(kDiscoveryUdpPort);
        const bool bound = (bind(uSock, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == 0);

        auto buildBeaconJson = [this]() -> std::string {
            std::string ip, db;
            {
                std::lock_guard<std::mutex> lk(m_impl->stateMutex);
                ip = m_impl->hostIp.ToStdString();
                db = std::string(m_impl->dbName.utf8_str().data());
            }
            const wxString hostName = wxGetHostName();
            rapidjson::StringBuffer sb;
            rapidjson::Writer<rapidjson::StringBuffer> w(sb);
            w.StartObject();
            w.Key("service");  w.String("haoke-mmex-sync");
            w.Key("host");     w.String(ip.c_str());
            w.Key("port");     w.Uint(m_port.load());
            w.Key("db");       w.String(db.c_str());
            w.Key("hostname"); w.String(hostName.utf8_str().data());
            w.EndObject();
            return std::string(sb.GetString(), sb.GetSize());
        };

        auto lastBeacon = std::chrono::steady_clock::now() - std::chrono::seconds(5);
        while (m_running.load()) {
            const auto now = std::chrono::steady_clock::now();
            if (now - lastBeacon >= std::chrono::seconds(3)) {
                lastBeacon = now;
                const std::string payload = buildBeaconJson();
                sockaddr_in bcast{};
                bcast.sin_family = AF_INET;
                bcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);
                bcast.sin_port = htons(kDiscoveryUdpPort);
                sendto(uSock, payload.data(), static_cast<int>(payload.size()), 0,
                       reinterpret_cast<const sockaddr*>(&bcast), sizeof(bcast));
            }

            if (bound) {
                fd_set rs;
                FD_ZERO(&rs);
                FD_SET(uSock, &rs);
                timeval tv{};
                tv.tv_sec = 0;
                tv.tv_usec = 300000;
                if (select(static_cast<int>(uSock) + 1, &rs, nullptr, nullptr, &tv) > 0) {
                    char msg[256] = {};
                    sockaddr_in from{};
#ifdef _WIN32
                    int fromLen = sizeof(from);
#else
                    socklen_t fromLen = sizeof(from);
#endif
                    const int n = static_cast<int>(recvfrom(uSock, msg, sizeof(msg) - 1, 0,
                                                            reinterpret_cast<sockaddr*>(&from), &fromLen));
                    if (n > 0 && std::string(msg, static_cast<size_t>(n)).find("HAOKE_MMEX_DISCOVER") != std::string::npos) {
                        const std::string payload = buildBeaconJson();
                        sendto(uSock, payload.data(), static_cast<int>(payload.size()), 0,
                               reinterpret_cast<const sockaddr*>(&from), fromLen);
                    }
                }
            }
            else {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
        }
        closeSocket(uSock);
        m_impl->udpSock = kInvalidSocket;
    });

    return true;
}

void HaokeLanSyncServer::stop()
{
    m_running.store(false);
    if (m_impl->httpListenSock != kInvalidSocket) {
        closeSocket(m_impl->httpListenSock);
        m_impl->httpListenSock = kInvalidSocket;
    }
    if (m_impl->httpThread.joinable()) {
        m_impl->httpThread.join();
    }
    if (m_impl->udpThread.joinable()) {
        m_impl->udpThread.join();
    }
    m_port.store(0);
}

wxString HaokeLanSyncServer::getHostIp() const
{
    std::lock_guard<std::mutex> lk(m_impl->stateMutex);
    return m_impl->hostIp;
}

wxString HaokeLanSyncServer::getPin() const
{
    std::lock_guard<std::mutex> lk(m_impl->stateMutex);
    return m_impl->pin;
}

wxString HaokeLanSyncServer::getPairUri() const
{
    std::lock_guard<std::mutex> lk(m_impl->stateMutex);
    const std::string dbEnc = urlEncodeSimple(std::string(m_impl->dbName.utf8_str().data()));
    return wxString::Format(
        "mmex-haoke-sync://pair?host=%s&port=%u&pin=%s&db=%s",
        m_impl->hostIp,
        static_cast<unsigned>(m_port.load()),
        m_impl->pin,
        wxString::FromAscii(dbEnc.c_str())
    );
}

} // namespace haoke
