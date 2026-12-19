#pragma once

#include <string>

namespace clicktab {

struct ReleaseInfo {
    std::string tag_name;
    std::string html_url;
    std::string exe_download_url;
    std::string sha256_download_url;
    bool valid = false;
};

enum class UpdateApplyStatus {
    Success,
    NetworkError,
    AccessDenied,
    HashMismatch,
    InvalidBinary,
    ReplaceFailed,
};

struct UpdateCheckResult {
    bool network_ok = false;
    bool update_available = false;
    ReleaseInfo release;
};

struct UpdateApplyResult {
    UpdateApplyStatus status = UpdateApplyStatus::NetworkError;
    std::string new_version;
};

// Pure testable helpers
int CompareSemVer(const std::string& a, const std::string& b);
ReleaseInfo ParseReleaseJson(const std::string& json);
std::string ParseSha256ForAsset(const std::string& sums_text, const std::string& filename);
std::string ComputeFileSha256(const std::wstring& path);

// Network & self-replace helpers
void CleanupOldUpdateBinary();
UpdateCheckResult CheckLatestRelease();
UpdateApplyResult DownloadAndStageUpdate(const ReleaseInfo& release);

} // namespace clicktab
