/*******************************************************
 Haoke Community Edition - Signed Client Updates v2 (Windows & macOS)
 Zero private keys, zero telemetry, zero automatic download/install.
 Ed25519 signature verification + identity + expiry + monotonic rollback guard.
 GNU GPL v2.0
 ********************************************************/
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class wxWindow;

namespace haoke
{

struct UpdateIdentity {
    std::string kind; // "authenticode" on Windows, "website" on macOS
    std::string publisher;
    std::string bundleId;
    std::string certificateSha256;
};

struct UpdateClientConfig {
    std::string softwareId;
    std::string platform;      // "Windows" or "macOS"
    std::string applicationId; // "org.moneymanagerex.mmex"
    std::string channel;       // "stable"
    UpdateIdentity identity;
    std::map<std::string, std::string> publicKeys; // keyId -> base64(32B raw Ed25519 pubkey)
};

struct UpdateDeviceInfo {
    int versionCode = 0;
    std::string osVersion;
    std::string architecture;
};

struct UpdateCheckpoint {
    int64_t revision = -1;
    std::string digest;
    int maxVersionCode = 0;
};

struct UpdateReleaseInfo {
    std::string releaseId;
    int versionCode = 0;
    std::string versionName;
    std::string notesZh;
    std::string notesEn;
    std::string pageUrl;
    std::string actionUrl;
    std::string sha256;
    int64_t sizeBytes = 0;
    int64_t expiresAtMs = 0;
};

struct UpdateVerifyResult {
    bool ok = false;
    std::string errorCode;
    std::string availability; // none, withdrawn, current, incompatible, available
    UpdateCheckpoint checkpoint;
    bool hasRelease = false;
    UpdateReleaseInfo release;
};

class HaokeUpdater
{
public:
    static constexpr const char* kSoftwareId = "9bd01770af47c65b";
    static constexpr const char* kApplicationId = "org.moneymanagerex.mmex";
    static constexpr const char* kChannel = "stable";
    static constexpr const char* kPinnedKeyId = "haoke-updates-000ef7a45a5a58d5";
    static constexpr const char* kPinnedPublicKeyBase64 = "+8cSV1C+t+6GipgPi3a2zjZ4T3W/Z+tZDKzzO4tQXOY=";
    static constexpr const char* kWinPublisher = "CN=Haoke Tools";
    static constexpr const char* kWinCertSha256 = "7b901b9abb66eb94a376de231ba1df28d421cbec23e7f129923de66826591620";
    static constexpr int kCurrentVersionCode = 1090502; // 1.9.5-haoke.2

    static bool verifyEd25519(
        const uint8_t pubKey32[32],
        const uint8_t* message,
        size_t messageLen,
        const uint8_t sig64[64]);

    static UpdateVerifyResult verifyEnvelope(
        const std::string& envelopeJson,
        const UpdateClientConfig& config,
        const UpdateDeviceInfo& device,
        const UpdateCheckpoint* checkpoint,
        int64_t nowMs);

    static UpdateClientConfig defaultRuntimeConfig();
    static UpdateDeviceInfo defaultRuntimeDevice();
    static std::string buildFeedUrl(const UpdateClientConfig& config);

    // Interactive / quiet desktop lifecycle entry points (UI thread safe)
    static void checkQuietlyOnStartup(wxWindow* parent);
    static void checkManually(wxWindow* parent);
    static void cancelPendingChecks();

    // Runs embedded verification against official Haoke v2 signed fixtures (used in self-tests)
    static bool runBuiltInFixtureSelfTest(std::string* outReport = nullptr);
};

} // namespace haoke
