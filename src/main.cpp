#include "config.h"
#include "exclusion.h"
#include "hook.h"
#include "startup.h"
#include "ui.h"
#include "updater.h"

#include <windows.h>

#include <string>

namespace {

constexpr const wchar_t* kMutexName = L"Local\\ClickTab_SingleInstance_Mutex_v1";
constexpr const wchar_t* kShowSettingsMsgName = L"ClickTab_ShowSettings_Msg";

clicktab::LaunchOptions ParseArgs(LPWSTR lpCmdLine) {
    clicktab::LaunchOptions opts;
    if (!lpCmdLine) return opts;
    const std::wstring cmd(lpCmdLine);
    if (cmd.find(L"--minimized") != std::wstring::npos) opts.minimized = true;
    if (cmd.find(L"--updated") != std::wstring::npos) opts.updated = true;
    if (cmd.find(L"--wait-mutex") != std::wstring::npos) opts.wait_mutex = true;
    return opts;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int) {
    const clicktab::LaunchOptions opts = ParseArgs(lpCmdLine);
    const UINT show_msg = RegisterWindowMessageW(kShowSettingsMsgName);

    HANDLE mutex = nullptr;
    const int max_attempts = opts.wait_mutex ? 30 : 1;
    for (int i = 0; i < max_attempts; ++i) {
        mutex = CreateMutexW(nullptr, TRUE, kMutexName);
        if (mutex && GetLastError() != ERROR_ALREADY_EXISTS) {
            break;
        }
        if (mutex) {
            CloseHandle(mutex);
            mutex = nullptr;
        }
        if (i + 1 < max_attempts) {
            Sleep(100);
        }
    }

    if (!mutex) {
        PostMessageW(HWND_BROADCAST, show_msg, 0, 0);
        return 0;
    }

    clicktab::CleanupOldUpdateBinary();

    const std::wstring config_path = clicktab::GetDefaultConfigPath();
    clicktab::AppConfig config = clicktab::LoadConfig(config_path);

    // If user enabled Admin mode and launched normally (not minimized at boot via task),
    // elevate cleanly on startup? Keep it non-intrusive: honor Admin checkbox only when requested
    // or started via Task Scheduler (which already runs elevated without UAC).
    if (config.start_with_windows && config.run_as_admin && clicktab::IsProcessElevated()) {
        clicktab::SyncStartupRegistration(true, true);
    }

    clicktab::ExclusionFilter filter;
    filter.SetExcludedApps(config.excluded_apps);
    filter.SetAutoExcludeWindowsGames(config.auto_exclude_windows_games);

    clicktab::HookEngine hook;
    hook.SetEnabled(config.enabled);
    hook.Install(hInstance, &filter);

    clicktab::AppUI ui(hInstance, config, config_path, filter, hook, mutex, show_msg);
    if (!ui.Initialize(opts)) {
        hook.Uninstall();
        CloseHandle(mutex);
        return 1;
    }

    const int exit_code = ui.RunMessageLoop();

    hook.Uninstall();
    if (mutex) {
        CloseHandle(mutex);
    }
    return exit_code;
}
