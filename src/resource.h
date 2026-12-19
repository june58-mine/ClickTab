#pragma once

#define IDI_APP_ACTIVE   101
#define IDI_APP_PAUSED   102

// Custom window messages
#define WM_APP_TRAY              (WM_APP + 1)
#define WM_APP_UPDATE_CHECK_DONE (WM_APP + 2)
#define WM_APP_UPDATE_APPLY_DONE (WM_APP + 3)

// Main settings controls
#define IDC_CHK_ENABLED          1001
#define IDC_COMBO_LANGUAGE       1002
#define IDC_LIST_EXCLUSIONS      1003
#define IDC_BTN_ADD_RUNNING      1004
#define IDC_BTN_BROWSE_EXE       1005
#define IDC_BTN_REMOVE           1006
#define IDC_CHK_STARTUP          1007
#define IDC_CHK_ADMIN            1008
#define IDC_CHK_AUTO_UPDATE      1009
#define IDC_LBL_UPDATE_STATUS    1010
#define IDC_BTN_CHECK_UPDATE     1011
#define IDC_BTN_APPLY_UPDATE     1012
#define IDC_BTN_OPEN_GITHUB      1013
#define IDC_BTN_MINIMIZE_TRAY    1014
#define IDC_BTN_EXIT_APP         1015
#define IDC_LBL_ADMIN_BADGE      1016
#define IDC_CHK_AUTO_GAMES       1017

// Running apps picker dialog controls
#define IDC_LIST_RUNNING         2001
#define IDC_BTN_REFRESH_RUNNING  2002
#define IDC_BTN_PICK_OK          2003
#define IDC_BTN_PICK_CANCEL      2004

// Tray menu commands
#define IDM_TRAY_OPEN            3001
#define IDM_TRAY_TOGGLE_ENABLED  3002
#define IDM_TRAY_CHECK_UPDATE    3003
#define IDM_TRAY_EXIT            3004
