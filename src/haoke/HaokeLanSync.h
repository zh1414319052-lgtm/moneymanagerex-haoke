/*******************************************************
 Haoke Community Edition Extension - Feature 2
 Cross-Platform LAN Direct Sync HTTP/UDP Server (Zero Cloud)
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include "base/_types.h"
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace haoke
{

struct LanSyncCallbacks
{
    // Export current open DB to outTempFile (must be executed on UI thread)
    std::function<bool(wxString& outTempFile, wxString& outDbName, int64& outTrxCount, bool& outEncrypted, wxString& outErr)> exportSnapshot;
    // Replace current open DB with incomingFile after creating a safety snapshot (executed on UI thread)
    std::function<bool(const wxString& incomingFile, wxString& outErr)> replaceDatabase;
    // Merge transactions/categories/payees from incomingFile into current DB (executed on UI thread)
    std::function<bool(const wxString& incomingFile, int& outMerged, int& outSkipped, wxString& outErr)> mergeDatabase;
    // Log status messages to UI
    std::function<void(const wxString& line)> onLog;
};

struct MergeStats
{
    bool     ok = false;
    int      mergedTransactions = 0;
    int      skippedDuplicates = 0;
    wxString error;
};

class HaokeLanSyncServer
{
public:
    static constexpr uint16_t kDefaultHttpPort = 40830;
    static constexpr uint16_t kDiscoveryUdpPort = 40829;

    HaokeLanSyncServer();
    ~HaokeLanSyncServer();

    static std::vector<wxString> detectLocalLanAddresses();
    static wxString generatePin6();
    static MergeStats mergeExternalDatabaseIntoCurrent(
        wxSQLite3Database* currentDb,
        const wxString& currentDbPath,
        const wxString& incomingDbPath
    );

    bool start(const wxString& dbDisplayName, uint16_t preferredPort, LanSyncCallbacks callbacks, wxString* errOut = nullptr);
    void stop();

    bool isRunning() const { return m_running.load(); }
    wxString getHostIp() const;
    uint16_t getPort() const { return m_port.load(); }
    wxString getPin() const;
    wxString getPairUri() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    std::atomic<bool>     m_running{false};
    std::atomic<uint16_t> m_port{0};
};

} // namespace haoke
