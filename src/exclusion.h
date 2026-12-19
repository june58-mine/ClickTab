#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace clicktab {

struct RunningAppInfo {
    std::wstring exe_name;      // lowercase basename e.g. L"notepad.exe"
    std::wstring display_title; // window title
    std::wstring full_path;     // full path if accessible
};

class ExclusionFilter {
public:
    void SetExcludedApps(const std::vector<std::wstring>& apps);
    std::vector<std::wstring> GetExcludedAppsSorted() const;

    void SetAutoExcludeWindowsGames(bool enabled);
    bool IsAutoExcludeWindowsGamesEnabled() const { return auto_exclude_windows_games_; }
    void RefreshWindowsGameList();
    void SetWindowsGameListForTest(const std::vector<std::wstring>& games);

    bool IsExcludedAtPoint(POINT pt);
    bool IsWindowExcluded(HWND hwnd);
    bool IsExeNameExcluded(const std::wstring& exe_name) const;

    static bool IsD3DFullscreenActive();
    static std::vector<std::wstring> QueryWindowsGameConfigStoreExes();
    static std::wstring NormalizeExeName(const std::wstring& input);
    static std::wstring QueryProcessImagePathByPid(DWORD pid);
    static std::vector<RunningAppInfo> EnumerateRunningApps();

private:
    struct CacheSlot {
        HWND hwnd = nullptr;
        DWORD pid = 0;
        uint64_t generation = 0;
        bool excluded = false;
    };

    void RefreshWindowsGameListIfChanged();
    bool LookupWindowExcludedCached(HWND hwnd);

    std::unordered_set<std::wstring> excluded_;
    std::unordered_set<std::wstring> windows_games_;
    bool auto_exclude_windows_games_ = false;
    bool using_test_games_ = false;
    bool games_loaded_ = false;
    FILETIME last_games_write_time_{};
    ULONGLONG last_games_check_tick_ = 0;
    std::array<CacheSlot, 4> cache_{};
    uint64_t generation_ = 1;
    size_t next_slot_ = 0;
};

} // namespace clicktab
