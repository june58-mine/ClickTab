#include "ui.h"
#include "exclusion.h"
#include "hook.h"
#include "i18n.h"
#include "resource.h"
#include "startup.h"
#include "updater.h"
#include "version.h"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace clicktab {

namespace {

constexpr const wchar_t* kMainWndClass = L"ClickTab_MainWindow_Class";
constexpr const wchar_t* kPickerWndClass = L"ClickTab_RunningPicker_Class";
constexpr UINT kTrayIconId = 1;

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::wstring FormatString(const wchar_t* fmt, const wchar_t* arg) {
    wchar_t buf[512]{};
    _snwprintf_s(buf, std::size(buf), _TRUNCATE, fmt, arg);
    return buf;
}

std::wstring StripLeadingV(const std::string& ver) {
    if (!ver.empty() && (ver[0] == 'v' || ver[0] == 'V')) {
        return Utf8ToWide(ver.substr(1));
    }
    return Utf8ToWide(ver);
}

int GetWindowDpiSafe(HWND hwnd) {
    if (hwnd) {
        const UINT d = GetDpiForWindow(hwnd);
        if (d > 0) return static_cast<int>(d);
    }
    HDC hdc = GetDC(nullptr);
    const int d = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return d > 0 ? d : 96;
}

struct PickerDialogState {
    AppUI* owner = nullptr;
    LanguageSetting lang = LanguageSetting::Auto;
    int dpi = 96;
    HFONT font = nullptr;
    HWND hwnd = nullptr;
    HWND lbl_hint = nullptr;
    HWND list = nullptr;
    HWND btn_refresh = nullptr;
    HWND btn_add = nullptr;
    HWND btn_cancel = nullptr;
    HIMAGELIST img_list = nullptr;
    std::vector<RunningAppInfo> apps;
    std::wstring chosen_exe;
    bool accepted = false;
    bool closed = false;

    int Spx(int px) const { return MulDiv(px, dpi, 96); }
};

void PopulatePickerList(PickerDialogState* st) {
    ListView_DeleteAllItems(st->list);
    if (st->img_list) {
        ImageList_RemoveAll(st->img_list);
    }
    st->apps = ExclusionFilter::EnumerateRunningApps();

    for (size_t i = 0; i < st->apps.size(); ++i) {
        const auto& app = st->apps[i];
        int img_idx = -1;
        if (st->img_list && !app.full_path.empty()) {
            SHFILEINFOW sfi{};
            if (SHGetFileInfoW(app.full_path.c_str(), 0, &sfi, sizeof(sfi),
                               SHGFI_ICON | SHGFI_SMALLICON) && sfi.hIcon) {
                img_idx = ImageList_AddIcon(st->img_list, sfi.hIcon);
                DestroyIcon(sfi.hIcon);
            }
        }

        LVITEMW item{};
        item.mask = LVIF_TEXT | (img_idx >= 0 ? LVIF_IMAGE : 0);
        item.iItem = static_cast<int>(i);
        item.iSubItem = 0;
        item.pszText = const_cast<wchar_t*>(app.exe_name.c_str());
        item.iImage = img_idx;
        ListView_InsertItem(st->list, &item);
        ListView_SetItemText(st->list, static_cast<int>(i), 1,
                             const_cast<wchar_t*>(app.display_title.c_str()));
    }
}

void AcceptPickerSelection(PickerDialogState* st) {
    const int sel = ListView_GetNextItem(st->list, -1, LVNI_SELECTED);
    if (sel >= 0 && static_cast<size_t>(sel) < st->apps.size()) {
        st->chosen_exe = st->apps[static_cast<size_t>(sel)].exe_name;
        st->accepted = true;
        DestroyWindow(st->hwnd);
    }
}

} // namespace

AppUI::AppUI(HINSTANCE hInstance,
             AppConfig& config,
             const std::wstring& config_path,
             ExclusionFilter& filter,
             HookEngine& hook,
             HANDLE single_instance_mutex,
             UINT show_settings_msg)
    : hinstance_(hInstance),
      config_(config),
      config_path_(config_path),
      filter_(filter),
      hook_(hook),
      mutex_(single_instance_mutex),
      show_settings_msg_(show_settings_msg) {
    taskbar_created_msg_ = RegisterWindowMessageW(L"TaskbarCreated");
}

AppUI::~AppUI() {
    RemoveTrayIcon();
    delete static_cast<ReleaseInfo*>(latest_release_);
    latest_release_ = nullptr;

    if (font_) DeleteObject(font_);
    if (font_bold_) DeleteObject(font_bold_);
    if (font_small_) DeleteObject(font_small_);
    if (icon_active_sm_) DestroyIcon(icon_active_sm_);
    if (icon_paused_sm_) DestroyIcon(icon_paused_sm_);
    if (icon_active_lg_) DestroyIcon(icon_active_lg_);
}

bool AppUI::Initialize(const LaunchOptions& opts) {
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    just_updated_ = opts.updated;
    dpi_ = GetWindowDpiSafe(nullptr);

    icon_active_lg_ = static_cast<HICON>(LoadImageW(
        hinstance_, MAKEINTRESOURCEW(IDI_APP_ACTIVE), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    icon_active_sm_ = static_cast<HICON>(LoadImageW(
        hinstance_, MAKEINTRESOURCEW(IDI_APP_ACTIVE), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    icon_paused_sm_ = static_cast<HICON>(LoadImageW(
        hinstance_, MAKEINTRESOURCEW(IDI_APP_PAUSED), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hinstance_;
    wc.hIcon = icon_active_lg_;
    wc.hIconSm = icon_active_sm_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kMainWndClass;
    RegisterClassExW(&wc);

    WNDCLASSEXW pwc{};
    pwc.cbSize = sizeof(pwc);
    pwc.style = CS_HREDRAW | CS_VREDRAW;
    pwc.lpfnWndProc = PickerWndProc;
    pwc.hInstance = hinstance_;
    pwc.hIcon = icon_active_lg_;
    pwc.hIconSm = icon_active_sm_;
    pwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    pwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    pwc.lpszClassName = kPickerWndClass;
    RegisterClassExW(&pwc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc{ 0, 0, Spx(560), Spx(524) };
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, static_cast<UINT>(dpi_));

    const int win_w = rc.right - rc.left;
    const int win_h = rc.bottom - rc.top;
    const int screen_w = GetSystemMetrics(SM_CXSCREEN);
    const int screen_h = GetSystemMetrics(SM_CYSCREEN);
    const int pos_x = (screen_w - win_w) / 2;
    const int pos_y = (screen_h - win_h) / 2;

    hwnd_ = CreateWindowExW(
        0, kMainWndClass, GetStrings(config_.language).window_title,
        style, pos_x, pos_y, win_w, win_h,
        nullptr, nullptr, hinstance_, this);
    if (!hwnd_) {
        return false;
    }

    AddTrayIcon();
    RefreshTrayIcon();

    if (just_updated_) {
        SetUpdateStatusText(FormatString(GetStrings(config_.language).upd_updated_ok_fmt, CLICKTAB_VERSION_WSTR));
    } else {
        SetUpdateStatusText(FormatString(GetStrings(config_.language).upd_idle_fmt, CLICKTAB_VERSION_WSTR));
    }

    if (!opts.minimized) {
        ShowSettingsWindow();
    }

    if (config_.auto_check_updates && !just_updated_) {
        StartUpdateCheck(false);
    }

    return true;
}

int AppUI::RunMessageLoop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (IsDialogMessageW(hwnd_, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void AppUI::ShowSettingsWindow() {
    if (!hwnd_) return;
    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_RESTORE);
    } else {
        ShowWindow(hwnd_, SW_SHOW);
    }
    SetForegroundWindow(hwnd_);
}

LRESULT CALLBACK AppUI::MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppUI* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<AppUI*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<AppUI*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMainMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK AppUI::ListViewSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                             UINT_PTR, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<AppUI*>(dwRefData);
    if (msg == WM_KEYDOWN && wParam == VK_DELETE && self) {
        self->RemoveSelectedExclusions();
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void AppUI::RefreshFont() {
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (font_bold_) { DeleteObject(font_bold_); font_bold_ = nullptr; }
    if (font_small_) { DeleteObject(font_small_); font_small_ = nullptr; }

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, static_cast<UINT>(dpi_))) {
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    }

    LOGFONTW lf = ncm.lfMessageFont;
    lf.lfHeight = -MulDiv(9, dpi_, 72);
    font_ = CreateFontIndirectW(&lf);

    LOGFONTW lfb = lf;
    lfb.lfWeight = FW_SEMIBOLD;
    font_bold_ = CreateFontIndirectW(&lfb);

    LOGFONTW lfs = lf;
    lfs.lfHeight = -MulDiv(8, dpi_, 72);
    font_small_ = CreateFontIndirectW(&lfs);
}

void AppUI::CreateControls(HWND hwnd) {
    initializing_controls_ = true;
    RefreshFont();

    lbl_subtitle_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                    0, 0, 0, 0, hwnd, nullptr, hinstance_, nullptr);
    chk_enabled_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                   0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_CHK_ENABLED), hinstance_, nullptr);
    lbl_language_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_RIGHT,
                                    0, 0, 0, 0, hwnd, nullptr, hinstance_, nullptr);
    combo_language_ = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                      0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_COMBO_LANGUAGE), hinstance_, nullptr);

    grp_exclusions_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                                      0, 0, 0, 0, hwnd, nullptr, hinstance_, nullptr);
    list_exclusions_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS,
                                       0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_LIST_EXCLUSIONS), hinstance_, nullptr);
    ListView_SetExtendedListViewStyle(list_exclusions_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SetWindowTheme(list_exclusions_, L"Explorer", nullptr);
    SetWindowSubclass(list_exclusions_, ListViewSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = const_cast<wchar_t*>(L"exe");
    col.cx = Spx(460);
    ListView_InsertColumn(list_exclusions_, 0, &col);

    btn_add_running_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                       0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_ADD_RUNNING), hinstance_, nullptr);
    btn_browse_exe_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_BROWSE_EXE), hinstance_, nullptr);
    btn_remove_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_REMOVE), hinstance_, nullptr);

    grp_options_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                                   0, 0, 0, 0, hwnd, nullptr, hinstance_, nullptr);
    chk_auto_games_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                      0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_CHK_AUTO_GAMES), hinstance_, nullptr);
    chk_startup_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                   0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_CHK_STARTUP), hinstance_, nullptr);
    chk_admin_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                 0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_CHK_ADMIN), hinstance_, nullptr);
    lbl_admin_badge_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_RIGHT,
                                       0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_LBL_ADMIN_BADGE), hinstance_, nullptr);
    chk_auto_update_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                       0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_CHK_AUTO_UPDATE), hinstance_, nullptr);

    grp_update_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                                  0, 0, 0, 0, hwnd, nullptr, hinstance_, nullptr);
    lbl_update_status_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS,
                                         0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_LBL_UPDATE_STATUS), hinstance_, nullptr);
    btn_check_update_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_CHECK_UPDATE), hinstance_, nullptr);
    btn_apply_update_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_APPLY_UPDATE), hinstance_, nullptr);
    btn_open_github_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                       0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_OPEN_GITHUB), hinstance_, nullptr);

    btn_minimize_tray_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                         0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_MINIMIZE_TRAY), hinstance_, nullptr);
    btn_exit_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_EXIT_APP), hinstance_, nullptr);

    const HWND all[] = {
        lbl_subtitle_, chk_enabled_, lbl_language_, combo_language_,
        grp_exclusions_, list_exclusions_, btn_add_running_, btn_browse_exe_, btn_remove_,
        grp_options_, chk_auto_games_, chk_startup_, chk_admin_, lbl_admin_badge_, chk_auto_update_,
        grp_update_, lbl_update_status_, btn_check_update_, btn_apply_update_, btn_open_github_,
        btn_minimize_tray_, btn_exit_
    };
    for (HWND c : all) {
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    SendMessageW(chk_enabled_, WM_SETFONT, reinterpret_cast<WPARAM>(font_bold_), TRUE);
    SendMessageW(lbl_subtitle_, WM_SETFONT, reinterpret_cast<WPARAM>(font_small_), TRUE);
    SendMessageW(lbl_admin_badge_, WM_SETFONT, reinterpret_cast<WPARAM>(font_small_), TRUE);

    SendMessageW(chk_enabled_, BM_SETCHECK, config_.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chk_auto_games_, BM_SETCHECK, config_.auto_exclude_windows_games ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chk_startup_, BM_SETCHECK, config_.start_with_windows ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chk_admin_, BM_SETCHECK, config_.run_as_admin ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chk_auto_update_, BM_SETCHECK, config_.auto_check_updates ? BST_CHECKED : BST_UNCHECKED, 0);

    ApplyLanguageStrings();
    RefreshExclusionList();

    RECT client{};
    GetClientRect(hwnd, &client);
    LayoutControls(client.right, client.bottom);

    initializing_controls_ = false;
}

void AppUI::LayoutControls(int w, int h) {
    const int pad = Spx(16);
    const int inner_w = w - pad * 2;

    // Top row: Enabled toggle + Language selector
    MoveWindow(chk_enabled_, pad, pad, Spx(250), Spx(24), TRUE);
    MoveWindow(lbl_language_, w - pad - Spx(208), pad + Spx(4), Spx(68), Spx(20), TRUE);
    MoveWindow(combo_language_, w - pad - Spx(134), pad, Spx(134), Spx(120), TRUE);

    // Subtitle
    MoveWindow(lbl_subtitle_, pad, pad + Spx(28), inner_w, Spx(18), TRUE);

    // Exclusions group
    const int grp_ex_y = pad + Spx(54);
    const int grp_ex_h = Spx(204);
    MoveWindow(grp_exclusions_, pad, grp_ex_y, inner_w, grp_ex_h, TRUE);

    const int gx = pad + Spx(12);
    const int gw = inner_w - Spx(24);
    const int lv_y = grp_ex_y + Spx(22);
    const int lv_h = grp_ex_h - Spx(68);
    MoveWindow(list_exclusions_, gx, lv_y, gw, lv_h, TRUE);
    ListView_SetColumnWidth(list_exclusions_, 0, gw - Spx(24));

    const int btn_y = lv_y + lv_h + Spx(8);
    const int btn_h = Spx(28);
    MoveWindow(btn_add_running_, gx, btn_y, Spx(152), btn_h, TRUE);
    MoveWindow(btn_browse_exe_, gx + Spx(160), btn_y, Spx(128), btn_h, TRUE);
    MoveWindow(btn_remove_, gx + gw - Spx(116), btn_y, Spx(116), btn_h, TRUE);

    // Options group
    const int grp_opt_y = grp_ex_y + grp_ex_h + Spx(12);
    const int grp_opt_h = Spx(122);
    MoveWindow(grp_options_, pad, grp_opt_y, inner_w, grp_opt_h, TRUE);

    MoveWindow(chk_auto_games_, gx, grp_opt_y + Spx(22), gw, Spx(22), TRUE);
    MoveWindow(chk_startup_, gx, grp_opt_y + Spx(46), gw, Spx(22), TRUE);
    MoveWindow(chk_admin_, gx, grp_opt_y + Spx(70), gw - Spx(96), Spx(22), TRUE);
    MoveWindow(lbl_admin_badge_, gx + gw - Spx(94), grp_opt_y + Spx(73), Spx(94), Spx(18), TRUE);
    MoveWindow(chk_auto_update_, gx, grp_opt_y + Spx(94), gw, Spx(22), TRUE);

    // Update group
    const int grp_upd_y = grp_opt_y + grp_opt_h + Spx(12);
    const int grp_upd_h = Spx(72);
    MoveWindow(grp_update_, pad, grp_upd_y, inner_w, grp_upd_h, TRUE);

    MoveWindow(lbl_update_status_, gx, grp_upd_y + Spx(24), gw, Spx(18), TRUE);
    const int ub_y = grp_upd_y + Spx(44);
    MoveWindow(btn_check_update_, gx, ub_y, Spx(126), Spx(24), TRUE);
    MoveWindow(btn_apply_update_, gx + Spx(134), ub_y, Spx(126), Spx(24), TRUE);
    MoveWindow(btn_open_github_, gx + gw - Spx(116), ub_y, Spx(116), Spx(24), TRUE);

    // Footer buttons
    const int foot_y = h - pad - Spx(28);
    MoveWindow(btn_minimize_tray_, w - pad - Spx(244), foot_y, Spx(138), Spx(28), TRUE);
    MoveWindow(btn_exit_, w - pad - Spx(98), foot_y, Spx(98), Spx(28), TRUE);
}

void AppUI::ApplyLanguageStrings() {
    const Strings& s = GetStrings(config_.language);
    SetWindowTextW(hwnd_, s.window_title);
    SetWindowTextW(lbl_subtitle_, s.subtitle);
    SetWindowTextW(chk_enabled_, s.chk_enabled);
    SetWindowTextW(lbl_language_, s.lbl_language);

    const bool prev_init = initializing_controls_;
    initializing_controls_ = true;
    SendMessageW(combo_language_, CB_RESETCONTENT, 0, 0);
    SendMessageW(combo_language_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.lang_auto));
    SendMessageW(combo_language_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.lang_ko));
    SendMessageW(combo_language_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.lang_en));
    SendMessageW(combo_language_, CB_SETCURSEL, static_cast<WPARAM>(config_.language), 0);
    initializing_controls_ = prev_init;

    SetWindowTextW(grp_exclusions_, s.grp_exclusions);
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT;
    col.pszText = const_cast<wchar_t*>(s.col_exe);
    ListView_SetColumn(list_exclusions_, 0, &col);

    SetWindowTextW(btn_add_running_, s.btn_add_running);
    SetWindowTextW(btn_browse_exe_, s.btn_browse_exe);
    SetWindowTextW(btn_remove_, s.btn_remove);

    SetWindowTextW(grp_options_, s.grp_options);
    SetWindowTextW(chk_auto_games_, s.chk_auto_games);
    SetWindowTextW(chk_startup_, s.chk_startup);
    SetWindowTextW(chk_admin_, s.chk_admin);
    SetWindowTextW(lbl_admin_badge_, IsProcessElevated() ? s.admin_badge_on : s.admin_badge_off);
    SetWindowTextW(chk_auto_update_, s.chk_auto_update);

    SetWindowTextW(grp_update_, s.grp_update);
    SetWindowTextW(btn_check_update_, s.btn_check_update);
    SetWindowTextW(btn_apply_update_, s.btn_apply_update);
    SetWindowTextW(btn_open_github_, s.btn_open_github);

    SetWindowTextW(btn_minimize_tray_, s.btn_minimize_tray);
    SetWindowTextW(btn_exit_, s.btn_exit);

    RefreshTrayIcon();
}

void AppUI::RefreshExclusionList() {
    SendMessageW(list_exclusions_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list_exclusions_);

    const auto apps = filter_.GetExcludedAppsSorted();
    for (size_t i = 0; i < apps.size(); ++i) {
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = const_cast<wchar_t*>(apps[i].c_str());
        ListView_InsertItem(list_exclusions_, &item);
    }

    SendMessageW(list_exclusions_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list_exclusions_, nullptr, TRUE);
}

void AppUI::AddTrayIcon() {
    if (!hwnd_ || tray_added_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = config_.enabled ? icon_active_sm_ : icon_paused_sm_;
    const Strings& s = GetStrings(config_.language);
    wcscpy_s(nid.szTip, config_.enabled ? s.tray_tooltip_on : s.tray_tooltip_off);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        tray_added_ = true;
    }
}

void AppUI::RemoveTrayIcon() {
    if (!hwnd_ || !tray_added_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    tray_added_ = false;
}

void AppUI::RefreshTrayIcon() {
    if (!hwnd_ || !tray_added_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_TIP;
    nid.hIcon = config_.enabled ? icon_active_sm_ : icon_paused_sm_;
    const Strings& s = GetStrings(config_.language);
    wcscpy_s(nid.szTip, config_.enabled ? s.tray_tooltip_on : s.tray_tooltip_off);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void AppUI::ShowTrayContextMenu() {
    const Strings& s = GetStrings(config_.language);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, IDM_TRAY_OPEN, s.tray_open);
    SetMenuDefaultItem(menu, IDM_TRAY_OPEN, FALSE);
    AppendMenuW(menu, MF_STRING | (config_.enabled ? MF_CHECKED : 0),
                IDM_TRAY_TOGGLE_ENABLED, s.tray_enabled);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_CHECK_UPDATE, s.tray_check_update);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, s.tray_exit);

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    const UINT cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                                    pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    switch (cmd) {
    case IDM_TRAY_OPEN:
        ShowSettingsWindow();
        break;
    case IDM_TRAY_TOGGLE_ENABLED:
        config_.enabled = !config_.enabled;
        hook_.SetEnabled(config_.enabled);
        if (chk_enabled_) {
            SendMessageW(chk_enabled_, BM_SETCHECK, config_.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        RefreshTrayIcon();
        SaveConfig(config_path_, config_);
        break;
    case IDM_TRAY_CHECK_UPDATE:
        ShowSettingsWindow();
        StartUpdateCheck(true);
        break;
    case IDM_TRAY_EXIT:
        quitting_ = true;
        DestroyWindow(hwnd_);
        break;
    default:
        break;
    }
}

void AppUI::SaveAndSyncFilter() {
    hook_.ForceRelease();
    filter_.SetExcludedApps(config_.excluded_apps);
    config_.excluded_apps = filter_.GetExcludedAppsSorted();
    SaveConfig(config_path_, config_);
    RefreshExclusionList();
}

void AppUI::AddExcludedApp(const std::wstring& exe_name) {
    const std::wstring norm = ExclusionFilter::NormalizeExeName(exe_name);
    if (norm.empty()) return;
    if (std::find(config_.excluded_apps.begin(), config_.excluded_apps.end(), norm) == config_.excluded_apps.end()) {
        config_.excluded_apps.push_back(norm);
        SaveAndSyncFilter();
    }
}

void AppUI::RemoveSelectedExclusions() {
    std::vector<std::wstring> to_remove;
    int idx = -1;
    while ((idx = ListView_GetNextItem(list_exclusions_, idx, LVNI_SELECTED)) != -1) {
        wchar_t buf[260]{};
        ListView_GetItemText(list_exclusions_, idx, 0, buf, static_cast<int>(std::size(buf)));
        if (buf[0] != L'\0') {
            to_remove.push_back(ExclusionFilter::NormalizeExeName(buf));
        }
    }
    if (to_remove.empty()) return;

    config_.excluded_apps.erase(
        std::remove_if(config_.excluded_apps.begin(), config_.excluded_apps.end(),
                       [&](const std::wstring& item) {
                           return std::find(to_remove.begin(), to_remove.end(), item) != to_remove.end();
                       }),
        config_.excluded_apps.end());
    SaveAndSyncFilter();
}

void AppUI::BrowseForExe() {
    const Strings& s = GetStrings(config_.language);
    std::wstring filter_str = s.browse_filter_label;
    filter_str.push_back(L'\0');
    filter_str += L"*.exe";
    filter_str.push_back(L'\0');
    filter_str.push_back(L'\0');

    wchar_t file_buf[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = filter_str.c_str();
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    if (GetOpenFileNameW(&ofn)) {
        AddExcludedApp(file_buf);
    }
}

LRESULT CALLBACK AppUI::PickerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PickerDialogState* st = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        st = static_cast<PickerDialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;
    } else {
        st = reinterpret_cast<PickerDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!st) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
    case WM_CREATE: {
        const Strings& s = GetStrings(st->lang);
        st->lbl_hint = CreateWindowExW(0, L"STATIC", s.picker_hint, WS_CHILD | WS_VISIBLE,
                                       0, 0, 0, 0, hwnd, nullptr, st->owner->hinstance_, nullptr);
        st->list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                   0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_LIST_RUNNING),
                                   st->owner->hinstance_, nullptr);
        ListView_SetExtendedListViewStyle(st->list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        SetWindowTheme(st->list, L"Explorer", nullptr);

        st->img_list = ImageList_Create(st->Spx(16), st->Spx(16), ILC_COLOR32 | ILC_MASK, 16, 16);
        ListView_SetImageList(st->list, st->img_list, LVSIL_SMALL);

        LVCOLUMNW c0{};
        c0.mask = LVCF_TEXT | LVCF_WIDTH;
        c0.pszText = const_cast<wchar_t*>(s.col_exe);
        c0.cx = st->Spx(170);
        ListView_InsertColumn(st->list, 0, &c0);

        LVCOLUMNW c1{};
        c1.mask = LVCF_TEXT | LVCF_WIDTH;
        c1.pszText = const_cast<wchar_t*>(s.col_app_title);
        c1.cx = st->Spx(280);
        ListView_InsertColumn(st->list, 1, &c1);

        st->btn_refresh = CreateWindowExW(0, L"BUTTON", s.picker_refresh,
                                          WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                          0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_REFRESH_RUNNING),
                                          st->owner->hinstance_, nullptr);
        st->btn_add = CreateWindowExW(0, L"BUTTON", s.picker_add,
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                      0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_PICK_OK),
                                      st->owner->hinstance_, nullptr);
        st->btn_cancel = CreateWindowExW(0, L"BUTTON", s.picker_cancel,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                         0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(IDC_BTN_PICK_CANCEL),
                                         st->owner->hinstance_, nullptr);

        for (HWND c : { st->lbl_hint, st->list, st->btn_refresh, st->btn_add, st->btn_cancel }) {
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
        }

        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int pad = st->Spx(14);
        MoveWindow(st->lbl_hint, pad, pad, rc.right - pad * 2, st->Spx(20), TRUE);
        const int ly = pad + st->Spx(26);
        const int lh = rc.bottom - ly - st->Spx(50);
        MoveWindow(st->list, pad, ly, rc.right - pad * 2, lh, TRUE);
        const int by = rc.bottom - pad - st->Spx(28);
        MoveWindow(st->btn_refresh, pad, by, st->Spx(104), st->Spx(28), TRUE);
        MoveWindow(st->btn_add, rc.right - pad - st->Spx(196), by, st->Spx(92), st->Spx(28), TRUE);
        MoveWindow(st->btn_cancel, rc.right - pad - st->Spx(96), by, st->Spx(96), st->Spx(28), TRUE);

        PopulatePickerList(st);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BTN_REFRESH_RUNNING:
            PopulatePickerList(st);
            return 0;
        case IDC_BTN_PICK_OK:
            AcceptPickerSelection(st);
            return 0;
        case IDC_BTN_PICK_CANCEL:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_NOTIFY: {
        const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
        if (nm->idFrom == IDC_LIST_RUNNING && nm->code == NM_DBLCLK) {
            AcceptPickerSelection(st);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (st->img_list) {
            ImageList_Destroy(st->img_list);
            st->img_list = nullptr;
        }
        st->closed = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void AppUI::OpenRunningAppsPicker() {
    PickerDialogState st;
    st.owner = this;
    st.lang = config_.language;
    st.dpi = dpi_;
    st.font = font_;

    const Strings& s = GetStrings(config_.language);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT rc{ 0, 0, Spx(500), Spx(380) };
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, static_cast<UINT>(dpi_));

    RECT parent_rc{};
    GetWindowRect(hwnd_, &parent_rc);
    const int pw = rc.right - rc.left;
    const int ph = rc.bottom - rc.top;
    const int px = parent_rc.left + ((parent_rc.right - parent_rc.left) - pw) / 2;
    const int py = parent_rc.top + ((parent_rc.bottom - parent_rc.top) - ph) / 2;

    EnableWindow(hwnd_, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kPickerWndClass, s.picker_title,
                               style, px, py, pw, ph, hwnd_, nullptr, hinstance_, &st);
    if (dlg) {
        ShowWindow(dlg, SW_SHOW);
        UpdateWindow(dlg);

        MSG msg{};
        while (!st.closed && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                DestroyWindow(dlg);
                continue;
            }
            if (!IsDialogMessageW(dlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    EnableWindow(hwnd_, TRUE);
    SetForegroundWindow(hwnd_);

    if (st.accepted && !st.chosen_exe.empty()) {
        AddExcludedApp(st.chosen_exe);
    }
}

void AppUI::OnToggleEnabled() {
    config_.enabled = (SendMessageW(chk_enabled_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    hook_.SetEnabled(config_.enabled);
    RefreshTrayIcon();
    SaveConfig(config_path_, config_);
}

void AppUI::OnToggleAutoGames() {
    config_.auto_exclude_windows_games = (SendMessageW(chk_auto_games_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    hook_.ForceRelease();
    filter_.SetAutoExcludeWindowsGames(config_.auto_exclude_windows_games);
    SaveConfig(config_path_, config_);
}

void AppUI::OnToggleStartup() {
    const bool want = (SendMessageW(chk_startup_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (want && config_.run_as_admin && !IsProcessElevated()) {
        const Strings& s = GetStrings(config_.language);
        const int ans = MessageBoxW(hwnd_, s.admin_prompt_msg, s.admin_prompt_title,
                                    MB_YESNO | MB_ICONQUESTION);
        if (ans == IDYES) {
            config_.start_with_windows = true;
            SaveConfig(config_path_, config_);
            if (RelaunchElevated(hwnd_, L"--wait-mutex")) {
                quitting_ = true;
                DestroyWindow(hwnd_);
                return;
            }
        }
        SendMessageW(chk_startup_, BM_SETCHECK, BST_UNCHECKED, 0);
        return;
    }

    config_.start_with_windows = want;
    SaveConfig(config_path_, config_);
    if (!SyncStartupRegistration(config_.start_with_windows, config_.run_as_admin)) {
        const Strings& s = GetStrings(config_.language);
        MessageBoxW(hwnd_, s.startup_error_msg, s.window_title, MB_OK | MB_ICONWARNING);
    }
}

void AppUI::OnToggleAdmin() {
    const bool want = (SendMessageW(chk_admin_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    const Strings& s = GetStrings(config_.language);

    if (want && !IsProcessElevated()) {
        const int ans = MessageBoxW(hwnd_, s.admin_prompt_msg, s.admin_prompt_title,
                                    MB_YESNO | MB_ICONQUESTION);
        if (ans == IDYES) {
            config_.run_as_admin = true;
            SaveConfig(config_path_, config_);
            if (RelaunchElevated(hwnd_, L"--wait-mutex")) {
                quitting_ = true;
                DestroyWindow(hwnd_);
                return;
            }
        }
        config_.run_as_admin = false;
        SendMessageW(chk_admin_, BM_SETCHECK, BST_UNCHECKED, 0);
        SaveConfig(config_path_, config_);
        return;
    }

    config_.run_as_admin = want;
    SaveConfig(config_path_, config_);
    if (config_.start_with_windows) {
        if (!SyncStartupRegistration(config_.start_with_windows, config_.run_as_admin)) {
            MessageBoxW(hwnd_, s.startup_error_msg, s.window_title, MB_OK | MB_ICONWARNING);
        }
    }
}

void AppUI::OnToggleAutoUpdate() {
    config_.auto_check_updates = (SendMessageW(chk_auto_update_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    SaveConfig(config_path_, config_);
}

void AppUI::OnLanguageChanged() {
    const int sel = static_cast<int>(SendMessageW(combo_language_, CB_GETCURSEL, 0, 0));
    if (sel < 0 || sel > 2) return;
    config_.language = static_cast<LanguageSetting>(sel);
    SaveConfig(config_path_, config_);
    ApplyLanguageStrings();

    const Strings& s = GetStrings(config_.language);
    if (update_available_ && latest_release_) {
        const auto* rel = static_cast<const ReleaseInfo*>(latest_release_);
        SetUpdateStatusText(FormatString(s.upd_available_fmt, StripLeadingV(rel->tag_name).c_str()));
    } else if (!update_busy_) {
        SetUpdateStatusText(FormatString(s.upd_idle_fmt, CLICKTAB_VERSION_WSTR));
    }
}

void AppUI::SetUpdateStatusText(const std::wstring& text) {
    if (lbl_update_status_) {
        SetWindowTextW(lbl_update_status_, text.c_str());
    }
}

namespace {

struct UpdateApplyThreadParams {
    HWND target = nullptr;
    ReleaseInfo release;
};

DWORD WINAPI UpdateCheckThreadProc(LPVOID param) {
    HWND target = static_cast<HWND>(param);
    auto* res = new UpdateCheckResult(CheckLatestRelease());
    PostMessageW(target, WM_APP_UPDATE_CHECK_DONE, 0, reinterpret_cast<LPARAM>(res));
    return 0;
}

DWORD WINAPI UpdateApplyThreadProc(LPVOID param) {
    std::unique_ptr<UpdateApplyThreadParams> p(static_cast<UpdateApplyThreadParams*>(param));
    auto* res = new UpdateApplyResult(DownloadAndStageUpdate(p->release));
    PostMessageW(p->target, WM_APP_UPDATE_APPLY_DONE, 0, reinterpret_cast<LPARAM>(res));
    return 0;
}

} // namespace

void AppUI::StartUpdateCheck(bool user_initiated) {
    if (update_busy_) return;
    update_busy_ = true;
    last_check_user_initiated_ = user_initiated;

    EnableWindow(btn_check_update_, FALSE);
    if (user_initiated) {
        SetUpdateStatusText(GetStrings(config_.language).upd_checking);
    }

    HANDLE h = CreateThread(nullptr, 0, UpdateCheckThreadProc, hwnd_, 0, nullptr);
    if (h) {
        CloseHandle(h);
    } else {
        update_busy_ = false;
        EnableWindow(btn_check_update_, TRUE);
    }
}

void AppUI::StartUpdateApply() {
    if (update_busy_ || !update_available_ || !latest_release_) return;
    update_busy_ = true;

    EnableWindow(btn_check_update_, FALSE);
    EnableWindow(btn_apply_update_, FALSE);
    SetUpdateStatusText(GetStrings(config_.language).upd_downloading);

    auto* params = new UpdateApplyThreadParams{ hwnd_, *static_cast<const ReleaseInfo*>(latest_release_) };
    HANDLE h = CreateThread(nullptr, 0, UpdateApplyThreadProc, params, 0, nullptr);
    if (h) {
        CloseHandle(h);
    } else {
        delete params;
        update_busy_ = false;
        EnableWindow(btn_check_update_, TRUE);
        EnableWindow(btn_apply_update_, TRUE);
    }
}

LRESULT AppUI::HandleMainMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == show_settings_msg_ && show_settings_msg_ != 0) {
        ShowSettingsWindow();
        return 0;
    }
    if (msg == taskbar_created_msg_ && taskbar_created_msg_ != 0) {
        tray_added_ = false;
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
    case WM_CREATE:
        CreateControls(hwnd);
        return 0;

    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            LayoutControls(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;

    case WM_DPICHANGED: {
        dpi_ = HIWORD(wParam);
        const auto* suggested = reinterpret_cast<const RECT*>(lParam);
        RefreshFont();
        const HWND all[] = {
            lbl_subtitle_, chk_enabled_, lbl_language_, combo_language_,
            grp_exclusions_, list_exclusions_, btn_add_running_, btn_browse_exe_, btn_remove_,
            grp_options_, chk_auto_games_, chk_startup_, chk_admin_, lbl_admin_badge_, chk_auto_update_,
            grp_update_, lbl_update_status_, btn_check_update_, btn_apply_update_, btn_open_github_,
            btn_minimize_tray_, btn_exit_
        };
        for (HWND c : all) {
            if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        }
        if (chk_enabled_) SendMessageW(chk_enabled_, WM_SETFONT, reinterpret_cast<WPARAM>(font_bold_), TRUE);
        if (lbl_subtitle_) SendMessageW(lbl_subtitle_, WM_SETFONT, reinterpret_cast<WPARAM>(font_small_), TRUE);
        if (lbl_admin_badge_) SendMessageW(lbl_admin_badge_, WM_SETFONT, reinterpret_cast<WPARAM>(font_small_), TRUE);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_COMMAND: {
        if (initializing_controls_) break;
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        switch (id) {
        case IDC_CHK_ENABLED:
            if (code == BN_CLICKED) OnToggleEnabled();
            return 0;
        case IDC_COMBO_LANGUAGE:
            if (code == CBN_SELCHANGE) OnLanguageChanged();
            return 0;
        case IDC_BTN_ADD_RUNNING:
            OpenRunningAppsPicker();
            return 0;
        case IDC_BTN_BROWSE_EXE:
            BrowseForExe();
            return 0;
        case IDC_BTN_REMOVE:
            RemoveSelectedExclusions();
            return 0;
        case IDC_CHK_AUTO_GAMES:
            if (code == BN_CLICKED) OnToggleAutoGames();
            return 0;
        case IDC_CHK_STARTUP:
            if (code == BN_CLICKED) OnToggleStartup();
            return 0;
        case IDC_CHK_ADMIN:
            if (code == BN_CLICKED) OnToggleAdmin();
            return 0;
        case IDC_CHK_AUTO_UPDATE:
            if (code == BN_CLICKED) OnToggleAutoUpdate();
            return 0;
        case IDC_BTN_CHECK_UPDATE:
            StartUpdateCheck(true);
            return 0;
        case IDC_BTN_APPLY_UPDATE:
            StartUpdateApply();
            return 0;
        case IDC_BTN_OPEN_GITHUB:
            ShellExecuteW(hwnd, L"open", CLICKTAB_REPO_URL_WSTR, nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        case IDC_BTN_MINIMIZE_TRAY:
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case IDC_BTN_EXIT_APP:
            quitting_ = true;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }

    case WM_APP_TRAY:
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
            ShowSettingsWindow();
        } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            ShowTrayContextMenu();
        }
        return 0;

    case WM_APP_UPDATE_CHECK_DONE: {
        std::unique_ptr<UpdateCheckResult> res(reinterpret_cast<UpdateCheckResult*>(lParam));
        update_busy_ = false;
        EnableWindow(btn_check_update_, TRUE);

        const Strings& s = GetStrings(config_.language);
        if (!res->network_ok) {
            if (last_check_user_initiated_) {
                SetUpdateStatusText(s.upd_error);
            }
            return 0;
        }

        if (res->update_available && !res->release.exe_download_url.empty()) {
            delete static_cast<ReleaseInfo*>(latest_release_);
            latest_release_ = new ReleaseInfo(res->release);
            update_available_ = true;
            ShowWindow(btn_apply_update_, SW_SHOW);
            EnableWindow(btn_apply_update_, TRUE);
            SetUpdateStatusText(FormatString(s.upd_available_fmt, StripLeadingV(res->release.tag_name).c_str()));
            if (!IsWindowVisible(hwnd_)) {
                // Surface a gentle tray balloon notification when a background check finds an update
                NOTIFYICONDATAW nid{};
                nid.cbSize = sizeof(nid);
                nid.hWnd = hwnd_;
                nid.uID = kTrayIconId;
                nid.uFlags = NIF_INFO;
                nid.dwInfoFlags = NIIF_INFO;
                wcscpy_s(nid.szInfoTitle, L"ClickTab");
                wcscpy_s(nid.szInfo, FormatString(s.upd_available_fmt, StripLeadingV(res->release.tag_name).c_str()).c_str());
                Shell_NotifyIconW(NIM_MODIFY, &nid);
            }
        } else {
            update_available_ = false;
            ShowWindow(btn_apply_update_, SW_HIDE);
            if (last_check_user_initiated_) {
                SetUpdateStatusText(FormatString(s.upd_up_to_date_fmt, CLICKTAB_VERSION_WSTR));
            }
        }
        return 0;
    }

    case WM_APP_UPDATE_APPLY_DONE: {
        std::unique_ptr<UpdateApplyResult> res(reinterpret_cast<UpdateApplyResult*>(lParam));
        update_busy_ = false;
        EnableWindow(btn_check_update_, TRUE);

        const Strings& s = GetStrings(config_.language);
        switch (res->status) {
        case UpdateApplyStatus::Success:
            SetUpdateStatusText(s.upd_restarting);
            hook_.Uninstall();
            RemoveTrayIcon();
            if (mutex_) {
                CloseHandle(mutex_);
                mutex_ = nullptr;
            }
            RelaunchNormal(L"--updated --wait-mutex");
            quitting_ = true;
            DestroyWindow(hwnd);
            return 0;
        case UpdateApplyStatus::AccessDenied:
            EnableWindow(btn_apply_update_, TRUE);
            SetUpdateStatusText(s.upd_access_denied);
            MessageBoxW(hwnd, s.upd_access_denied, s.window_title, MB_OK | MB_ICONWARNING);
            break;
        case UpdateApplyStatus::HashMismatch:
            EnableWindow(btn_apply_update_, TRUE);
            SetUpdateStatusText(s.upd_hash_mismatch);
            MessageBoxW(hwnd, s.upd_hash_mismatch, s.window_title, MB_OK | MB_ICONERROR);
            break;
        default:
            EnableWindow(btn_apply_update_, TRUE);
            SetUpdateStatusText(s.upd_error);
            break;
        }
        return 0;
    }

    case WM_CLOSE:
        if (!quitting_) {
            // Close button hides to tray so ClickTab keeps running in background.
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace clicktab
