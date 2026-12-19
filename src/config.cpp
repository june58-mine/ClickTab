#include "config.h"
#include "exclusion.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <sstream>
#include <unordered_set>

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

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Trim(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == L' ' || s[start] == L'\t' || s[start] == L'\r' || s[start] == L'\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == L' ' || s[end - 1] == L'\t' || s[end - 1] == L'\r' || s[end - 1] == L'\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

bool EnsureParentDirectoryExists(const std::wstring& file_path) {
    const size_t pos = file_path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return true;
    const std::wstring dir = file_path.substr(0, pos);
    if (dir.empty()) return true;

    const int rc = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS;
}

bool ParseBool(const std::wstring& v, bool fallback) {
    if (v == L"1" || v == L"true" || v == L"TRUE" || v == L"yes") return true;
    if (v == L"0" || v == L"false" || v == L"FALSE" || v == L"no") return false;
    return fallback;
}

} // namespace

std::wstring GetDefaultConfigPath() {
    PWSTR appdata = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata)) && appdata) {
        dir = appdata;
        CoTaskMemFree(appdata);
    } else {
        wchar_t buf[MAX_PATH]{};
        const DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring exe(buf, len);
        const size_t slash = exe.find_last_of(L"\\/");
        dir = (slash == std::wstring::npos) ? L"." : exe.substr(0, slash);
    }
    return dir + L"\\ClickTab\\config.ini";
}

AppConfig LoadConfig(const std::wstring& path) {
    AppConfig cfg;

    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return cfg;
    }

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart <= 0 || fileSize.QuadPart > 1024 * 1024) {
        CloseHandle(hFile);
        return cfg;
    }

    std::string bytes(static_cast<size_t>(fileSize.QuadPart), '\0');
    DWORD read = 0;
    const BOOL ok = ReadFile(hFile, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(hFile);
    if (!ok || read == 0) {
        return cfg;
    }
    bytes.resize(read);

    // Strip UTF-8 BOM if present
    if (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        bytes.erase(0, 3);
    }

    std::wstring text = Utf8ToWide(bytes);
    std::wstringstream ss(text);
    std::wstring line;
    std::wstring section;
    std::unordered_set<std::wstring> seen;

    while (std::getline(ss, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == L';' || line[0] == L'#') {
            continue;
        }
        if (line.front() == L'[' && line.back() == L']') {
            section = Trim(line.substr(1, line.size() - 2));
            continue;
        }

        if (section == L"Settings") {
            const size_t eq = line.find(L'=');
            if (eq == std::wstring::npos) continue;
            const std::wstring key = Trim(line.substr(0, eq));
            const std::wstring val = Trim(line.substr(eq + 1));

            if (key == L"enabled") {
                cfg.enabled = ParseBool(val, cfg.enabled);
            } else if (key == L"start_with_windows") {
                cfg.start_with_windows = ParseBool(val, cfg.start_with_windows);
            } else if (key == L"run_as_admin") {
                cfg.run_as_admin = ParseBool(val, cfg.run_as_admin);
            } else if (key == L"auto_check_updates") {
                cfg.auto_check_updates = ParseBool(val, cfg.auto_check_updates);
            } else if (key == L"auto_exclude_windows_games") {
                cfg.auto_exclude_windows_games = ParseBool(val, cfg.auto_exclude_windows_games);
            } else if (key == L"language") {
                if (val == L"ko" || val == L"KO") cfg.language = LanguageSetting::Ko;
                else if (val == L"en" || val == L"EN") cfg.language = LanguageSetting::En;
                else cfg.language = LanguageSetting::Auto;
            }
        } else if (section == L"Exclusions") {
            std::wstring exe = ExclusionFilter::NormalizeExeName(line);
            if (!exe.empty() && seen.insert(exe).second) {
                cfg.excluded_apps.push_back(std::move(exe));
            }
        }
    }

    std::sort(cfg.excluded_apps.begin(), cfg.excluded_apps.end());
    return cfg;
}

bool SaveConfig(const std::wstring& path, const AppConfig& cfg) {
    if (!EnsureParentDirectoryExists(path)) {
        return false;
    }

    std::wostringstream out;
    out << L"[Settings]\r\n";
    out << L"enabled=" << (cfg.enabled ? L"1" : L"0") << L"\r\n";
    out << L"language=";
    switch (cfg.language) {
    case LanguageSetting::Ko: out << L"ko"; break;
    case LanguageSetting::En: out << L"en"; break;
    default: out << L"auto"; break;
    }
    out << L"\r\n";
    out << L"start_with_windows=" << (cfg.start_with_windows ? L"1" : L"0") << L"\r\n";
    out << L"run_as_admin=" << (cfg.run_as_admin ? L"1" : L"0") << L"\r\n";
    out << L"auto_check_updates=" << (cfg.auto_check_updates ? L"1" : L"0") << L"\r\n";
    out << L"auto_exclude_windows_games=" << (cfg.auto_exclude_windows_games ? L"1" : L"0") << L"\r\n";
    out << L"\r\n[Exclusions]\r\n";

    std::vector<std::wstring> unique_apps;
    std::unordered_set<std::wstring> seen;
    for (const auto& app : cfg.excluded_apps) {
        std::wstring norm = ExclusionFilter::NormalizeExeName(app);
        if (!norm.empty() && seen.insert(norm).second) {
            unique_apps.push_back(std::move(norm));
        }
    }
    std::sort(unique_apps.begin(), unique_apps.end());
    for (const auto& app : unique_apps) {
        out << app << L"\r\n";
    }

    const std::string utf8 = WideToUtf8(out.str());
    const std::wstring tmp_path = path + L".tmp";

    HANDLE hFile = CreateFileW(tmp_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    const BOOL ok = WriteFile(hFile, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    FlushFileBuffers(hFile);
    CloseHandle(hFile);
    if (!ok || written != utf8.size()) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }

    if (!MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }
    return true;
}

} // namespace clicktab
