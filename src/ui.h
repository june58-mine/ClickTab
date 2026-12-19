#pragma once

#include <windows.h>

#include "config.h"

namespace clicktab {

class ExclusionFilter;
class HookEngine;

struct LaunchOptions {
    bool minimized = false;
    bool updated = false;
    bool wait_mutex = false;
};

class AppUI {
public:
    AppUI(HINSTANCE hInstance,
          AppConfig& config,
          const std::wstring& config_path,
          ExclusionFilter& filter,
          HookEngine& hook,
          HANDLE single_instance_mutex,
          UINT show_settings_msg);
    ~AppUI();

    bool Initialize(const LaunchOptions& opts);
    int RunMessageLoop();

    void ShowSettingsWindow();

private:
    static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK PickerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK ListViewSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                                 UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    LRESULT HandleMainMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void CreateControls(HWND hwnd);
    void LayoutControls(int client_w, int client_h);
    void ApplyLanguageStrings();
    void RefreshFont();
    void RefreshExclusionList();
    void RefreshTrayIcon();
    void AddTrayIcon();
    void RemoveTrayIcon();
    void ShowTrayContextMenu();

    void AddExcludedApp(const std::wstring& exe_name);
    void RemoveSelectedExclusions();
    void BrowseForExe();
    void OpenRunningAppsPicker();

    void OnToggleEnabled();
    void OnToggleAutoGames();
    void OnToggleStartup();
    void OnToggleAdmin();
    void OnToggleAutoUpdate();
    void OnLanguageChanged();

    void StartUpdateCheck(bool user_initiated);
    void StartUpdateApply();
    void SetUpdateStatusText(const std::wstring& text);
    void SaveAndSyncFilter();

    int Spx(int px) const { return MulDiv(px, dpi_, 96); }

    HINSTANCE hinstance_ = nullptr;
    AppConfig& config_;
    std::wstring config_path_;
    ExclusionFilter& filter_;
    HookEngine& hook_;
    HANDLE mutex_ = nullptr;
    UINT show_settings_msg_ = 0;
    UINT taskbar_created_msg_ = 0;

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT font_bold_ = nullptr;
    HFONT font_small_ = nullptr;
    HICON icon_active_sm_ = nullptr;
    HICON icon_paused_sm_ = nullptr;
    HICON icon_active_lg_ = nullptr;
    int dpi_ = 96;

    // Controls
    HWND lbl_subtitle_ = nullptr;
    HWND chk_enabled_ = nullptr;
    HWND lbl_language_ = nullptr;
    HWND combo_language_ = nullptr;
    HWND grp_exclusions_ = nullptr;
    HWND list_exclusions_ = nullptr;
    HWND btn_add_running_ = nullptr;
    HWND btn_browse_exe_ = nullptr;
    HWND btn_remove_ = nullptr;
    HWND grp_options_ = nullptr;
    HWND chk_auto_games_ = nullptr;
    HWND chk_startup_ = nullptr;
    HWND chk_admin_ = nullptr;
    HWND lbl_admin_badge_ = nullptr;
    HWND chk_auto_update_ = nullptr;
    HWND grp_update_ = nullptr;
    HWND lbl_update_status_ = nullptr;
    HWND btn_check_update_ = nullptr;
    HWND btn_apply_update_ = nullptr;
    HWND btn_open_github_ = nullptr;
    HWND btn_minimize_tray_ = nullptr;
    HWND btn_exit_ = nullptr;

    // Updater state
    bool update_busy_ = false;
    bool update_available_ = false;
    bool last_check_user_initiated_ = false;
    bool just_updated_ = false;
    // Pointer to heap ReleaseInfo stored when an update is found
    void* latest_release_ = nullptr;

    bool quitting_ = false;
    bool tray_added_ = false;
    bool initializing_controls_ = false;
};

} // namespace clicktab
