#pragma once

#include "config.h"

namespace clicktab {

struct Strings {
    const wchar_t* window_title;
    const wchar_t* subtitle;
    const wchar_t* chk_enabled;
    const wchar_t* lbl_language;
    const wchar_t* lang_auto;
    const wchar_t* lang_ko;
    const wchar_t* lang_en;
    const wchar_t* grp_exclusions;
    const wchar_t* col_exe;
    const wchar_t* col_app_title;
    const wchar_t* btn_add_running;
    const wchar_t* btn_browse_exe;
    const wchar_t* btn_remove;
    const wchar_t* grp_options;
    const wchar_t* chk_auto_games;
    const wchar_t* chk_startup;
    const wchar_t* chk_admin;
    const wchar_t* chk_auto_update;
    const wchar_t* admin_badge_on;
    const wchar_t* admin_badge_off;
    const wchar_t* grp_update;
    const wchar_t* btn_check_update;
    const wchar_t* btn_apply_update;
    const wchar_t* btn_open_github;
    const wchar_t* btn_minimize_tray;
    const wchar_t* btn_exit;

    // Update status messages
    const wchar_t* upd_idle_fmt;
    const wchar_t* upd_checking;
    const wchar_t* upd_up_to_date_fmt;
    const wchar_t* upd_available_fmt;
    const wchar_t* upd_downloading;
    const wchar_t* upd_error;
    const wchar_t* upd_hash_mismatch;
    const wchar_t* upd_access_denied;
    const wchar_t* upd_restarting;
    const wchar_t* upd_updated_ok_fmt;

    // Picker dialog
    const wchar_t* picker_title;
    const wchar_t* picker_hint;
    const wchar_t* picker_refresh;
    const wchar_t* picker_add;
    const wchar_t* picker_cancel;

    // Tray menu & tooltips
    const wchar_t* tray_tooltip_on;
    const wchar_t* tray_tooltip_off;
    const wchar_t* tray_open;
    const wchar_t* tray_enabled;
    const wchar_t* tray_check_update;
    const wchar_t* tray_exit;

    // Dialog notices
    const wchar_t* browse_filter_label;
    const wchar_t* admin_prompt_title;
    const wchar_t* admin_prompt_msg;
    const wchar_t* startup_error_msg;
};

bool ResolveIsKorean(LanguageSetting setting);
const Strings& GetStrings(LanguageSetting setting);

} // namespace clicktab
