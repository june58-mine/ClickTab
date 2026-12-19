#include "exclusion.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cwctype>

namespace clicktab {

namespace {

struct LocalUnicodeString {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
};

struct LocalSystemProcessIdInfo {
    PVOID ProcessId;
    LocalUnicodeString ImageName;
};

using NtQuerySystemInformationFn = LONG(WINAPI*)(ULONG, PVOID, ULONG, PULONG);

constexpr ULONG kSystemProcessIdInformation = 0x58;

std::wstring ToLower(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& ch : out) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return out;
}

std::wstring ExtractBasename(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return path;
    }
    return path.substr(pos + 1);
}

std::wstring QueryImagePathViaNt(DWORD pid) {
    static NtQuerySystemInformationFn fn = []() -> NtQuerySystemInformationFn {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return nullptr;
        return reinterpret_cast<NtQuerySystemInformationFn>(
            reinterpret_cast<void*>(GetProcAddress(ntdll, "NtQuerySystemInformation")));
    }();
    if (!fn) {
        return {};
    }

    std::wstring buf(1024, L'\0');
    LocalSystemProcessIdInfo info{};
    info.ProcessId = reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(pid));
    info.ImageName.Length = 0;
    info.ImageName.MaximumLength = static_cast<USHORT>(buf.size() * sizeof(wchar_t));
    info.ImageName.Buffer = buf.data();

    LONG status = fn(kSystemProcessIdInformation, &info, sizeof(info), nullptr);
    if (status == static_cast<LONG>(0xC0000004L) && info.ImageName.MaximumLength > 0) {
        buf.resize(info.ImageName.MaximumLength / sizeof(wchar_t) + 1);
        info.ImageName.Buffer = buf.data();
        info.ImageName.MaximumLength = static_cast<USHORT>(buf.size() * sizeof(wchar_t));
        status = fn(kSystemProcessIdInformation, &info, sizeof(info), nullptr);
    }

    if (status >= 0 && info.ImageName.Buffer && info.ImageName.Length > 0) {
        return std::wstring(info.ImageName.Buffer, info.ImageName.Length / sizeof(wchar_t));
    }
    return {};
}

bool IsShellDesktopClass(HWND hwnd) {
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, static_cast<int>(std::size(cls))) <= 0) {
        return false;
    }
    return wcscmp(cls, L"Progman") == 0 ||
           wcscmp(cls, L"WorkerW") == 0 ||
           wcscmp(cls, L"Shell_TrayWnd") == 0 ||
           wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

bool IsWindowCloaked(HWND hwnd) {
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
        return cloaked != FALSE;
    }
    return false;
}

} // namespace

std::wstring ExclusionFilter::NormalizeExeName(const std::wstring& input) {
    std::wstring trimmed = input;
    while (!trimmed.empty() && std::iswspace(trimmed.front())) trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && std::iswspace(trimmed.back())) trimmed.pop_back();
    if (trimmed.empty()) return {};
    return ToLower(ExtractBasename(trimmed));
}

void ExclusionFilter::SetExcludedApps(const std::vector<std::wstring>& apps) {
    excluded_.clear();
    for (const auto& app : apps) {
        std::wstring norm = NormalizeExeName(app);
        if (!norm.empty()) {
            excluded_.insert(std::move(norm));
        }
    }
    ++generation_;
    cache_.fill(CacheSlot{});
}

std::vector<std::wstring> ExclusionFilter::GetExcludedAppsSorted() const {
    std::vector<std::wstring> out(excluded_.begin(), excluded_.end());
    std::sort(out.begin(), out.end());
    return out;
}

void ExclusionFilter::SetAutoExcludeWindowsGames(bool enabled) {
    if (auto_exclude_windows_games_ == enabled && (!enabled || games_loaded_)) {
        return;
    }
    auto_exclude_windows_games_ = enabled;
    ++generation_;
    cache_.fill(CacheSlot{});
    if (enabled && !using_test_games_ && !games_loaded_) {
        RefreshWindowsGameList();
    }
}

void ExclusionFilter::RefreshWindowsGameList() {
    if (using_test_games_) return;

    HKEY hKey = nullptr;
    FILETIME ft{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                         nullptr, nullptr, nullptr, nullptr, &ft);
        RegCloseKey(hKey);
    }

    const auto games = QueryWindowsGameConfigStoreExes();
    windows_games_.clear();
    for (const auto& exe : games) {
        windows_games_.insert(exe);
    }
    last_games_write_time_ = ft;
    last_games_check_tick_ = GetTickCount64();
    games_loaded_ = true;
    ++generation_;
    cache_.fill(CacheSlot{});
}

void ExclusionFilter::RefreshWindowsGameListIfChanged() {
    if (!auto_exclude_windows_games_ || using_test_games_) return;

    const ULONGLONG now = GetTickCount64();
    if (games_loaded_ && (now - last_games_check_tick_) < 10000ULL) {
        return;
    }
    last_games_check_tick_ = now;

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return;
    }

    FILETIME ft{};
    const LONG rc = RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                     nullptr, nullptr, nullptr, nullptr, &ft);
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS) {
        return;
    }

    if (!games_loaded_ ||
        ft.dwLowDateTime != last_games_write_time_.dwLowDateTime ||
        ft.dwHighDateTime != last_games_write_time_.dwHighDateTime) {
        RefreshWindowsGameList();
    }
}

void ExclusionFilter::SetWindowsGameListForTest(const std::vector<std::wstring>& games) {
    windows_games_.clear();
    for (const auto& app : games) {
        std::wstring norm = NormalizeExeName(app);
        if (!norm.empty()) {
            windows_games_.insert(std::move(norm));
        }
    }
    using_test_games_ = true;
    games_loaded_ = true;
    ++generation_;
    cache_.fill(CacheSlot{});
}

bool ExclusionFilter::IsD3DFullscreenActive() {
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        return state == QUNS_RUNNING_D3D_FULL_SCREEN;
    }
    return false;
}

std::vector<std::wstring> ExclusionFilter::QueryWindowsGameConfigStoreExes() {
    std::vector<std::wstring> results;
    std::unordered_set<std::wstring> seen;

    HKEY hRoot = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, KEY_READ, &hRoot) != ERROR_SUCCESS) {
        return results;
    }

    DWORD index = 0;
    wchar_t subkey_name[256]{};
    for (;;) {
        DWORD name_len = static_cast<DWORD>(std::size(subkey_name));
        const LONG rc = RegEnumKeyExW(hRoot, index++, subkey_name, &name_len, nullptr, nullptr, nullptr, nullptr);
        if (rc != ERROR_SUCCESS) {
            break;
        }

        wchar_t exe_path[1024]{};
        DWORD path_bytes = sizeof(exe_path);
        const LONG val_rc = RegGetValueW(hRoot, subkey_name, L"MatchedExeFullPath",
                                         RRF_RT_REG_SZ, nullptr, exe_path, &path_bytes);
        if (val_rc == ERROR_SUCCESS && exe_path[0] != L'\0') {
            std::wstring norm = NormalizeExeName(exe_path);
            if (!norm.empty() && norm != L"explorer.exe" && seen.insert(norm).second) {
                results.push_back(std::move(norm));
            }
        }
    }

    RegCloseKey(hRoot);
    std::sort(results.begin(), results.end());
    return results;
}

bool ExclusionFilter::IsExeNameExcluded(const std::wstring& exe_name) const {
    if (!auto_exclude_windows_games_ && excluded_.empty()) return false;
    const std::wstring norm = NormalizeExeName(exe_name);
    if (norm.empty()) return false;
    if (excluded_.find(norm) != excluded_.end()) return true;
    if (auto_exclude_windows_games_ && windows_games_.find(norm) != windows_games_.end()) return true;
    return false;
}

std::wstring ExclusionFilter::QueryProcessImagePathByPid(DWORD pid) {
    if (pid == 0) return {};

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (proc) {
        wchar_t path[1024]{};
        DWORD size = static_cast<DWORD>(std::size(path));
        const BOOL ok = QueryFullProcessImageNameW(proc, 0, path, &size);
        CloseHandle(proc);
        if (ok && size > 0) {
            return std::wstring(path, size);
        }
    }

    // Fallback for protected / anti-cheat processes where OpenProcess is denied.
    return QueryImagePathViaNt(pid);
}

bool ExclusionFilter::LookupWindowExcludedCached(HWND hwnd) {
    if (!hwnd || (!auto_exclude_windows_games_ && excluded_.empty())) return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return false;

    for (const auto& slot : cache_) {
        if (slot.hwnd == hwnd && slot.pid == pid && slot.generation == generation_) {
            return slot.excluded;
        }
    }

    const std::wstring path = QueryProcessImagePathByPid(pid);
    const bool is_excluded = !path.empty() && IsExeNameExcluded(path);

    cache_[next_slot_] = CacheSlot{ hwnd, pid, generation_, is_excluded };
    next_slot_ = (next_slot_ + 1) % cache_.size();
    return is_excluded;
}

bool ExclusionFilter::IsWindowExcluded(HWND hwnd) {
    if (!hwnd) return false;
    HWND root = GetAncestor(hwnd, GA_ROOT);
    return LookupWindowExcludedCached(root ? root : hwnd);
}

bool ExclusionFilter::IsExcludedAtPoint(POINT pt) {
    if (!auto_exclude_windows_games_ && excluded_.empty()) return false;

    if (auto_exclude_windows_games_) {
        RefreshWindowsGameListIfChanged();
        if (IsD3DFullscreenActive()) {
            return true;
        }
    }

    HWND fg = GetForegroundWindow();
    if (fg && LookupWindowExcludedCached(fg)) {
        return true;
    }

    HWND under = WindowFromPoint(pt);
    if (under) {
        HWND root = GetAncestor(under, GA_ROOT);
        if (root && root != fg && LookupWindowExcludedCached(root)) {
            return true;
        }
    }
    return false;
}

std::vector<RunningAppInfo> ExclusionFilter::EnumerateRunningApps() {
    struct EnumCtx {
        DWORD self_pid;
        std::unordered_set<std::wstring> seen_exes;
        std::vector<RunningAppInfo> results;
    } ctx{ GetCurrentProcessId(), {}, {} };

    EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lParam);
        if (!IsWindowVisible(hwnd)) return TRUE;
        if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
        const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (ex_style & WS_EX_TOOLWINDOW) return TRUE;
        if (IsShellDesktopClass(hwnd)) return TRUE;
        if (IsWindowCloaked(hwnd)) return TRUE;

        const int title_len = GetWindowTextLengthW(hwnd);
        if (title_len <= 0) return TRUE;

        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0 || pid == c->self_pid) return TRUE;

        const std::wstring full_path = QueryProcessImagePathByPid(pid);
        if (full_path.empty()) return TRUE;

        const std::wstring exe = NormalizeExeName(full_path);
        if (exe.empty() || exe == L"applicationframehost.exe") return TRUE;
        if (c->seen_exes.find(exe) != c->seen_exes.end()) return TRUE;

        std::wstring title(static_cast<size_t>(title_len) + 1, L'\0');
        const int copied = GetWindowTextW(hwnd, title.data(), title_len + 1);
        title.resize(copied > 0 ? static_cast<size_t>(copied) : 0);
        if (title.empty()) return TRUE;

        c->seen_exes.insert(exe);
        c->results.push_back(RunningAppInfo{ exe, std::move(title), full_path });
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    std::sort(ctx.results.begin(), ctx.results.end(),
              [](const RunningAppInfo& a, const RunningAppInfo& b) {
                  return a.exe_name < b.exe_name;
              });
    return ctx.results;
}

} // namespace clicktab
