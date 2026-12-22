/*******************************************************
 Haoke Community Edition Extension - Feature 4
 Local Snapshot & One-Click Time-Machine Rollback
 GNU GPL v2.0
 ********************************************************/

#include "HaokeSnapshotManager.h"
#include "HaokeCommon.h"

#include <wx/dir.h>
#include <wx/file.h>
#include <wx/filename.h>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>

namespace haoke
{

namespace
{

wxString sanitizeStem(const wxString& stem)
{
    wxString out;
    for (wxUniChar ch : stem) {
        if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?'
            || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out += '_';
        }
        else {
            out += ch;
        }
    }
    return out.empty() ? wxString("default_db") : out;
}

bool writeMetaFile(const SnapshotInfo& info)
{
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("id");         w.String(info.id.utf8_str().data());
    w.Key("createdIso"); w.String(info.createdIso.utf8_str().data());
    w.Key("reason");     w.String(info.reason.utf8_str().data());
    w.Key("sizeBytes");  w.Uint64(info.sizeBytes);
    w.Key("sha256");     w.String(info.sha256.utf8_str().data());
    w.Key("trxCount");   w.Int64(info.trxCount.GetValue());
    w.EndObject();

    wxFile f;
    if (!f.Create(info.metaPath, true)) return false;
    const std::string data(sb.GetString(), sb.GetSize());
    return f.Write(data.data(), data.size()) == data.size();
}

bool readMetaFile(const wxString& metaPath, SnapshotInfo& info)
{
    wxString text;
    if (!readTextFileAutoEncoding(metaPath, text)) return false;
    rapidjson::Document doc;
    doc.Parse(text.utf8_str().data());
    if (doc.HasParseError() || !doc.IsObject()) return false;

    if (doc.HasMember("id") && doc["id"].IsString())
        info.id = wxString::FromUTF8(doc["id"].GetString());
    if (doc.HasMember("createdIso") && doc["createdIso"].IsString())
        info.createdIso = wxString::FromUTF8(doc["createdIso"].GetString());
    if (doc.HasMember("reason") && doc["reason"].IsString())
        info.reason = wxString::FromUTF8(doc["reason"].GetString());
    if (doc.HasMember("sizeBytes") && doc["sizeBytes"].IsUint64())
        info.sizeBytes = doc["sizeBytes"].GetUint64();
    if (doc.HasMember("sha256") && doc["sha256"].IsString())
        info.sha256 = wxString::FromUTF8(doc["sha256"].GetString());
    if (doc.HasMember("trxCount") && doc["trxCount"].IsInt64())
        info.trxCount = doc["trxCount"].GetInt64();
    return true;
}

} // namespace

wxString HaokeSnapshotManager::getSnapshotDir(const wxString& dbPath)
{
    wxFileName fn(dbPath);
    wxString baseDir = fn.GetPath();
    if (baseDir.empty()) {
        baseDir = wxStandardPaths::Get().GetUserDataDir();
    }
    wxFileName dir(baseDir, wxEmptyString);
    dir.AppendDir("haoke_snapshots");
    dir.AppendDir(sanitizeStem(fn.GetName()));
    return dir.GetPath();
}

bool HaokeSnapshotManager::createSnapshot(
    wxSQLite3Database* db,
    const wxString& dbPath,
    const wxString& reason,
    SnapshotInfo* outInfo,
    wxString* errOut,
    int maxKeep)
{
    if (dbPath.empty() || !wxFileExists(dbPath)) {
        if (errOut) *errOut = tr("当前账本文件不存在，无法创建快照。", "Database file not found.");
        return false;
    }

    const wxString snapDir = getSnapshotDir(dbPath);
    if (!wxDirExists(snapDir)) {
        if (!wxFileName::Mkdir(snapDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
            if (errOut) *errOut = tr("无法创建快照目录：", "Failed to create snapshot directory: ") + snapDir;
            return false;
        }
    }

    const wxDateTime now = wxDateTime::Now();
    const wxString ext = wxFileName(dbPath).GetExt().empty() ? wxString("mmb") : wxFileName(dbPath).GetExt();
    const wxString stamp = now.Format("%Y%m%d_%H%M%S");
    const wxString id = wxString::Format("%s_%03d", stamp, static_cast<int>(now.GetMillisecond()));

    wxFileName snapFn(snapDir, id + "." + ext);
    const wxString snapPath = snapFn.GetFullPath();
    const wxString metaPath = snapPath + ".meta.json";

    int64 trxCount = 0;
    bool copied = false;

    if (db && db->IsOpen()) {
        try {
            wxSQLite3ResultSet rs = db->ExecuteQuery(
                "SELECT COUNT(*) FROM CHECKINGACCOUNT_V1 WHERE DELETEDTIME IS NULL OR DELETEDTIME = '';"
            );
            if (rs.NextRow()) {
                trxCount = rs.GetInt64(0);
            }
            rs.Finalize();
        }
        catch (...) {
            trxCount = 0;
        }

        // Prefer VACUUM INTO for unencrypted SQLite (guarantees atomic consistent snapshot)
        if (!db->IsEncrypted()) {
            try {
                wxString sql = wxString::Format("VACUUM INTO '%s';", escapeSqlLiteral(snapPath));
                db->ExecuteUpdate(sql);
                copied = wxFileExists(snapPath);
            }
            catch (...) {
                copied = false;
            }
        }

        if (!copied) {
            try {
                db->ExecuteUpdate("PRAGMA wal_checkpoint(TRUNCATE);");
            }
            catch (...) {}
        }
    }

    if (!copied) {
        if (!wxCopyFile(dbPath, snapPath, true)) {
            if (errOut) *errOut = tr("复制账本快照文件失败。", "Failed to copy database file for snapshot.");
            return false;
        }
    }

    SnapshotInfo info;
    info.id = id;
    info.filePath = snapPath;
    info.metaPath = metaPath;
    info.createdIso = now.FormatISOCombined(' ');
    info.reason = reason.empty() ? tr("手动快照", "Manual Snapshot") : reason;
    const wxULongLong sz = wxFileName::GetSize(snapPath);
    info.sizeBytes = (sz != wxInvalidSize) ? static_cast<uint64_t>(sz.GetValue()) : 0ULL;
    info.sha256 = sha256File(snapPath);
    info.trxCount = trxCount;

    writeMetaFile(info);
    if (maxKeep > 0) {
        pruneSnapshots(dbPath, maxKeep);
    }

    if (outInfo) {
        *outInfo = info;
    }
    return true;
}

std::vector<SnapshotInfo> HaokeSnapshotManager::listSnapshots(const wxString& dbPath)
{
    std::vector<SnapshotInfo> result;
    const wxString snapDir = getSnapshotDir(dbPath);
    if (!wxDirExists(snapDir)) return result;

    wxDir dir(snapDir);
    if (!dir.IsOpened()) return result;

    wxString filename;
    bool cont = dir.GetFirst(&filename, wxEmptyString, wxDIR_FILES);
    while (cont) {
        if (filename.EndsWith(".mmb") || filename.EndsWith(".emb")) {
            wxFileName fn(snapDir, filename);
            SnapshotInfo info;
            info.filePath = fn.GetFullPath();
            info.metaPath = info.filePath + ".meta.json";
            info.id = fn.GetName();

            if (!wxFileExists(info.metaPath) || !readMetaFile(info.metaPath, info)) {
                wxDateTime modTime = fn.GetModificationTime();
                info.createdIso = modTime.IsValid() ? modTime.FormatISOCombined(' ') : info.id;
                info.reason = tr("本地快照", "Local Snapshot");
                const wxULongLong sz = wxFileName::GetSize(info.filePath);
                info.sizeBytes = (sz != wxInvalidSize) ? static_cast<uint64_t>(sz.GetValue()) : 0ULL;
            }
            result.push_back(std::move(info));
        }
        cont = dir.GetNext(&filename);
    }

    std::sort(result.begin(), result.end(), [](const SnapshotInfo& a, const SnapshotInfo& b) {
        return a.id > b.id;
    });
    return result;
}

bool HaokeSnapshotManager::deleteSnapshot(const SnapshotInfo& info)
{
    bool ok = true;
    if (!info.filePath.empty() && wxFileExists(info.filePath)) {
        ok = wxRemoveFile(info.filePath) && ok;
    }
    if (!info.metaPath.empty() && wxFileExists(info.metaPath)) {
        wxRemoveFile(info.metaPath);
    }
    return ok;
}

void HaokeSnapshotManager::pruneSnapshots(const wxString& dbPath, int maxKeep)
{
    if (maxKeep <= 0) return;
    auto list = listSnapshots(dbPath);
    for (size_t i = static_cast<size_t>(maxKeep); i < list.size(); ++i) {
        deleteSnapshot(list[i]);
    }
}

bool HaokeSnapshotManager::verifySqliteFile(
    const wxString& filePath,
    bool expectEncrypted,
    wxString* errOut)
{
    if (!wxFileExists(filePath)) {
        if (errOut) *errOut = tr("目标账本文件不存在。", "Target database file does not exist.");
        return false;
    }

    const wxULongLong sz = wxFileName::GetSize(filePath);
    if (sz == wxInvalidSize || sz < 4096) {
        if (errOut) *errOut = tr("账本文件大小异常（过小），拒绝覆盖。", "Database file is too small or invalid.");
        return false;
    }

    if (expectEncrypted) {
        return true;
    }

    wxFile f;
    if (!f.Open(filePath, wxFile::read)) {
        if (errOut) *errOut = tr("无法读取账本文件。", "Unable to open database file for verification.");
        return false;
    }
    char hdr[16] = {};
    if (f.Read(hdr, 16) != 16 || std::memcmp(hdr, "SQLite format 3\0", 16) != 0) {
        if (errOut) *errOut = tr("文件不是有效的 SQLite 账本格式。", "File is not a valid SQLite database.");
        return false;
    }
    f.Close();

    try {
        wxSQLite3Database checkDb;
        checkDb.Open(filePath, wxEmptyString, WXSQLITE_OPEN_READONLY);
        wxSQLite3ResultSet rs = checkDb.ExecuteQuery("PRAGMA integrity_check;");
        wxString status;
        if (rs.NextRow()) {
            status = rs.GetAsString(0);
        }
        rs.Finalize();
        checkDb.Close();
        if (!status.IsSameAs("ok", false)) {
            if (errOut) *errOut = tr("SQLite 完整性校验未通过：", "SQLite integrity_check failed: ") + status;
            return false;
        }
    }
    catch (const wxSQLite3Exception& e) {
        if (errOut) *errOut = tr("SQLite 校验异常：", "SQLite check exception: ") + e.GetMessage();
        return false;
    }
    return true;
}

} // namespace haoke
