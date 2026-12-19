#pragma once

#include <string>
#include <vector>

namespace clicktab {

enum class LanguageSetting {
    Auto = 0,
    Ko = 1,
    En = 2,
};

struct AppConfig {
    bool enabled = true;
    LanguageSetting language = LanguageSetting::Auto;
    bool start_with_windows = false;
    bool run_as_admin = false;
    bool auto_check_updates = true;
    bool auto_exclude_windows_games = true;
    std::vector<std::wstring> excluded_apps;
};

std::wstring GetDefaultConfigPath();
AppConfig LoadConfig(const std::wstring& path);
bool SaveConfig(const std::wstring& path, const AppConfig& cfg);

} // namespace clicktab
