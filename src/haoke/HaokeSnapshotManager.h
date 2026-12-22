/*******************************************************
 Haoke Community Edition Extension - Feature 4
 Local Snapshot & One-Click Time-Machine Rollback
 GNU GPL v2.0
 ********************************************************/

#pragma once

#include "base/_defs.h"
#include "base/_types.h"
#include <cstdint>
#include <vector>

namespace haoke
{

struct SnapshotInfo
{
    wxString id;
    wxString filePath;
    wxString metaPath;
    wxString createdIso;
    wxString reason;
    uint64_t sizeBytes = 0;
    wxString sha256;
    int64    trxCount = 0;
};

class HaokeSnapshotManager
{
public:
    static wxString getSnapshotDir(const wxString& dbPath);

    static bool createSnapshot(
        wxSQLite3Database* db,
        const wxString& dbPath,
        const wxString& reason,
        SnapshotInfo* outInfo = nullptr,
        wxString* errOut = nullptr,
        int maxKeep = 20
    );

    static std::vector<SnapshotInfo> listSnapshots(const wxString& dbPath);
    static bool deleteSnapshot(const SnapshotInfo& info);
    static void pruneSnapshots(const wxString& dbPath, int maxKeep = 20);

    static bool verifySqliteFile(
        const wxString& filePath,
        bool expectEncrypted,
        wxString* errOut = nullptr
    );
};

} // namespace haoke
