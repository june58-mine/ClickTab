#include "updater.h"
#include "startup.h"
#include "version.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>
#include <vector>

namespace clicktab {

namespace {

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool valid = false;
};

SemVer ParseSemVer(const std::string& raw) {
    size_t i = 0;
    while (i < raw.size() && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
    if (i < raw.size() && (raw[i] == 'v' || raw[i] == 'V')) ++i;

    int parts[3] = { 0, 0, 0 };
    int count = 0;
    while (count < 3 && i < raw.size()) {
        if (!std::isdigit(static_cast<unsigned char>(raw[i]))) break;
        int val = 0;
        while (i < raw.size() && std::isdigit(static_cast<unsigned char>(raw[i]))) {
            val = val * 10 + (raw[i] - '0');
            ++i;
        }
        parts[count++] = val;
        if (i < raw.size() && raw[i] == '.') {
            ++i;
        } else {
            break;
        }
    }
    SemVer v;
    v.major = parts[0];
    v.minor = parts[1];
    v.patch = parts[2];
    v.valid = count > 0;
    return v;
}

// Minimal JSON string-field extractor (handles escaped slashes and quotes).
bool ExtractJsonString(const std::string& json, size_t start_pos, const char* key,
                       std::string& out_val, size_t* out_end = nullptr, size_t limit_pos = std::string::npos) {
    const std::string pattern = std::string("\"") + key + "\"";
    size_t pos = json.find(pattern, start_pos);
    while (pos != std::string::npos && pos < limit_pos) {
        size_t colon = pos + pattern.size();
        while (colon < json.size() && std::isspace(static_cast<unsigned char>(json[colon]))) ++colon;
        if (colon < json.size() && json[colon] == ':') {
            size_t q = colon + 1;
            while (q < json.size() && std::isspace(static_cast<unsigned char>(json[q]))) ++q;
            if (q < json.size() && json[q] == '"') {
                ++q;
                std::string result;
                while (q < json.size()) {
                    const char ch = json[q++];
                    if (ch == '"') {
                        out_val = std::move(result);
                        if (out_end) *out_end = q;
                        return true;
                    }
                    if (ch == '\\' && q < json.size()) {
                        const char esc = json[q++];
                        switch (esc) {
                        case '"': result.push_back('"'); break;
                        case '\\': result.push_back('\\'); break;
                        case '/': result.push_back('/'); break;
                        case 'n': result.push_back('\n'); break;
                        case 'r': result.push_back('\r'); break;
                        case 't': result.push_back('\t'); break;
                        default: result.push_back(esc); break;
                        }
                    } else {
                        result.push_back(ch);
                    }
                }
                return false;
            }
        }
        pos = json.find(pattern, pos + pattern.size());
    }
    return false;
}

bool HttpGetToBuffer(const std::wstring& url, const wchar_t* accept,
                     std::string* out_body, const std::wstring* out_file_path,
                     DWORD* out_win32_error = nullptr) {
    if (out_win32_error) *out_win32_error = 0;

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
        return false;
    }

    const bool is_https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    const std::wstring agent = std::wstring(L"ClickTab/") + CLICKTAB_VERSION_WSTR;
    HINTERNET hSession = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 8000, 8000, 15000, 30000);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
    WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    const wchar_t* accept_types[] = { accept, nullptr };
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, nullptr,
                                            WINHTTP_NO_REFERER, accept_types,
                                            is_https ? WINHTTP_FLAG_SECURE : 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

    bool ok = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(hRequest, nullptr);

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    if (ok) {
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size, WINHTTP_NO_HEADER_INDEX);
        if (status_code < 200 || status_code >= 300) {
            ok = false;
        }
    }

    HANDLE hFile = INVALID_HANDLE_VALUE;
    if (ok && out_file_path) {
        hFile = CreateFileW(out_file_path->c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) {
            if (out_win32_error) *out_win32_error = GetLastError();
            ok = false;
        }
    }

    if (ok) {
        constexpr size_t kMaxBytes = 20 * 1024 * 1024;
        size_t total = 0;
        std::array<char, 16384> chunk{};
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
                ok = false;
                break;
            }
            if (avail == 0) break;

            DWORD to_read = static_cast<DWORD>(std::min<size_t>(avail, chunk.size()));
            DWORD read = 0;
            if (!WinHttpReadData(hRequest, chunk.data(), to_read, &read)) {
                ok = false;
                break;
            }
            if (read == 0) break;

            total += read;
            if (total > kMaxBytes) {
                ok = false;
                break;
            }

            if (out_file_path) {
                DWORD written = 0;
                if (!WriteFile(hFile, chunk.data(), read, &written, nullptr) || written != read) {
                    if (out_win32_error) *out_win32_error = GetLastError();
                    ok = false;
                    break;
                }
            } else if (out_body) {
                out_body->append(chunk.data(), read);
            }
        }
    }

    if (hFile != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(hFile);
        CloseHandle(hFile);
        if (!ok && out_file_path) {
            DeleteFileW(out_file_path->c_str());
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool VerifyPeHeader(const std::wstring& path) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    char magic[2]{};
    DWORD read = 0;
    const BOOL ok = ReadFile(hFile, magic, 2, &read, nullptr);
    CloseHandle(hFile);
    return ok && read == 2 && magic[0] == 'M' && magic[1] == 'Z';
}

} // namespace

int CompareSemVer(const std::string& a, const std::string& b) {
    const SemVer va = ParseSemVer(a);
    const SemVer vb = ParseSemVer(b);
    if (!va.valid || !vb.valid) {
        return a == b ? 0 : (a < b ? -1 : 1);
    }
    if (va.major != vb.major) return va.major < vb.major ? -1 : 1;
    if (va.minor != vb.minor) return va.minor < vb.minor ? -1 : 1;
    if (va.patch != vb.patch) return va.patch < vb.patch ? -1 : 1;
    return 0;
}

ReleaseInfo ParseReleaseJson(const std::string& json) {
    ReleaseInfo info;
    if (!ExtractJsonString(json, 0, "tag_name", info.tag_name)) {
        return info;
    }
    ExtractJsonString(json, 0, "html_url", info.html_url);

    // Walk objects inside the "assets" array.
    const size_t assets_key = json.find("\"assets\"");
    if (assets_key != std::string::npos) {
        size_t pos = json.find('[', assets_key);
        if (pos != std::string::npos) {
            ++pos;
            while (pos < json.size()) {
                while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
                if (pos >= json.size() || json[pos] == ']') break;
                if (json[pos] != '{') {
                    ++pos;
                    continue;
                }

                // Find matching '}' tracking string literals and nesting.
                int depth = 0;
                bool in_str = false;
                size_t obj_start = pos;
                size_t obj_end = pos;
                for (; obj_end < json.size(); ++obj_end) {
                    const char ch = json[obj_end];
                    if (in_str) {
                        if (ch == '\\') {
                            ++obj_end;
                        } else if (ch == '"') {
                            in_str = false;
                        }
                    } else {
                        if (ch == '"') in_str = true;
                        else if (ch == '{') ++depth;
                        else if (ch == '}') {
                            --depth;
                            if (depth == 0) break;
                        }
                    }
                }
                if (depth != 0) break;

                std::string name;
                std::string dl_url;
                ExtractJsonString(json, obj_start, "name", name, nullptr, obj_end);
                ExtractJsonString(json, obj_start, "browser_download_url", dl_url, nullptr, obj_end);

                const std::string name_lower = ToLowerAscii(name);
                if (name_lower == "clicktab.exe" && !dl_url.empty()) {
                    info.exe_download_url = dl_url;
                } else if (name_lower == "sha256sums.txt" && !dl_url.empty()) {
                    info.sha256_download_url = dl_url;
                }

                pos = obj_end + 1;
            }
        }
    }

    info.valid = !info.tag_name.empty();
    return info;
}

std::string ParseSha256ForAsset(const std::string& sums_text, const std::string& filename) {
    const std::string target_lower = ToLowerAscii(filename);
    std::istringstream iss(sums_text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 65) continue;

        // Expected format: "<64-hex>  <filename>" or "<64-hex> *<filename>"
        std::string hash = line.substr(0, 64);
        bool all_hex = true;
        for (char ch : hash) {
            if (!std::isxdigit(static_cast<unsigned char>(ch))) {
                all_hex = false;
                break;
            }
        }
        if (!all_hex) continue;

        size_t p = 64;
        while (p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == '*')) ++p;
        std::string name = line.substr(p);
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();

        if (ToLowerAscii(name) == target_lower) {
            return ToLowerAscii(hash);
        }
    }
    return {};
}

std::string ComputeFileSha256(const std::wstring& path) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return {};

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::string hex_out;

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0) {
        if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) >= 0) {
            std::array<unsigned char, 16384> buf{};
            bool ok = true;
            for (;;) {
                DWORD read = 0;
                if (!ReadFile(hFile, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr)) {
                    ok = false;
                    break;
                }
                if (read == 0) break;
                if (BCryptHashData(hHash, buf.data(), read, 0) < 0) {
                    ok = false;
                    break;
                }
            }

            if (ok) {
                std::array<unsigned char, 32> digest{};
                if (BCryptFinishHash(hHash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    hex_out.reserve(64);
                    for (unsigned char b : digest) {
                        hex_out.push_back(kHex[(b >> 4) & 0xF]);
                        hex_out.push_back(kHex[b & 0xF]);
                    }
                }
            }
            BCryptDestroyHash(hHash);
        }
        BCryptCloseAlgorithmProvider(hAlg, 0);
    }

    CloseHandle(hFile);
    return hex_out;
}

void CleanupOldUpdateBinary() {
    const std::wstring exe = GetCurrentExePath();
    if (exe.empty()) return;
    DeleteFileW((exe + L".old").c_str());
    DeleteFileW((exe + L".new").c_str());
}

UpdateCheckResult CheckLatestRelease() {
    UpdateCheckResult res;
    const std::wstring api_url = std::wstring(L"https://api.github.com/repos/") +
                                 CLICKTAB_GITHUB_OWNER_WSTR + L"/" +
                                 CLICKTAB_GITHUB_REPO_WSTR + L"/releases/latest";

    std::string body;
    if (!HttpGetToBuffer(api_url, L"application/vnd.github+json", &body, nullptr)) {
        return res;
    }

    ReleaseInfo info = ParseReleaseJson(body);
    if (!info.valid) {
        return res;
    }

    res.network_ok = true;
    res.release = std::move(info);
    res.update_available = CompareSemVer(res.release.tag_name, CLICKTAB_VERSION_STR) > 0;
    return res;
}

UpdateApplyResult DownloadAndStageUpdate(const ReleaseInfo& release) {
    UpdateApplyResult result;
    result.new_version = release.tag_name;

    if (release.exe_download_url.empty()) {
        result.status = UpdateApplyStatus::NetworkError;
        return result;
    }

    const std::wstring exe_path = GetCurrentExePath();
    if (exe_path.empty()) {
        result.status = UpdateApplyStatus::ReplaceFailed;
        return result;
    }
    const std::wstring new_path = exe_path + L".new";
    const std::wstring old_path = exe_path + L".old";

    // Download expected SHA-256 checksum first if provided.
    std::string expected_hash;
    if (!release.sha256_download_url.empty()) {
        std::string sums_text;
        if (!HttpGetToBuffer(Utf8ToWide(release.sha256_download_url), L"text/plain", &sums_text, nullptr)) {
            result.status = UpdateApplyStatus::NetworkError;
            return result;
        }
        expected_hash = ParseSha256ForAsset(sums_text, "ClickTab.exe");
        if (expected_hash.empty()) {
            result.status = UpdateApplyStatus::HashMismatch;
            return result;
        }
    }

    // Download binary to <exe>.new in the same directory for atomic rename.
    DWORD win32_err = 0;
    if (!HttpGetToBuffer(Utf8ToWide(release.exe_download_url), L"application/octet-stream",
                         nullptr, &new_path, &win32_err)) {
        result.status = (win32_err == ERROR_ACCESS_DENIED)
                            ? UpdateApplyStatus::AccessDenied
                            : UpdateApplyStatus::NetworkError;
        return result;
    }

    if (!VerifyPeHeader(new_path)) {
        DeleteFileW(new_path.c_str());
        result.status = UpdateApplyStatus::InvalidBinary;
        return result;
    }

    if (!expected_hash.empty()) {
        const std::string actual_hash = ComputeFileSha256(new_path);
        if (actual_hash.empty() || actual_hash != expected_hash) {
            DeleteFileW(new_path.c_str());
            result.status = UpdateApplyStatus::HashMismatch;
            return result;
        }
    }

    // Atomically swap running executable: current -> .old, .new -> current.
    DeleteFileW(old_path.c_str());
    if (!MoveFileExW(exe_path.c_str(), old_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        const DWORD err = GetLastError();
        DeleteFileW(new_path.c_str());
        result.status = (err == ERROR_ACCESS_DENIED)
                            ? UpdateApplyStatus::AccessDenied
                            : UpdateApplyStatus::ReplaceFailed;
        return result;
    }

    if (!MoveFileExW(new_path.c_str(), exe_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        // Rollback!
        MoveFileExW(old_path.c_str(), exe_path.c_str(), MOVEFILE_REPLACE_EXISTING);
        DeleteFileW(new_path.c_str());
        result.status = UpdateApplyStatus::ReplaceFailed;
        return result;
    }

    result.status = UpdateApplyStatus::Success;
    return result;
}

} // namespace clicktab
