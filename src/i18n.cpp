#include "i18n.h"

#include <windows.h>

namespace clicktab {

namespace {

const Strings kKoStrings = {
    L"ClickTab 설정",
    L"좌클릭 유지 + 우클릭으로 Alt-Tab  |  열린 상태에서 마우스 휠로 이전/다음 창 이동",
    L"마우스 Alt-Tab 활성화",
    L"언어:",
    L"자동 (시스템)",
    L"한국어",
    L"English",
    L"예외 앱 목록 (.exe) — 등록된 앱에서는 작동하지 않습니다",
    L"실행 파일 (.exe)",
    L"창 제목",
    L"실행 중인 앱 추가...",
    L"파일 찾아보기...",
    L"선택 제거",
    L"시스템 옵션",
    L"Windows 인식 게임에서 자동 비활성화 (Game Mode / D3D)",
    L"Windows 시작 시 자동 실행",
    L"관리자 권한 모드 (관리자 창에서도 작동)",
    L"시작 시 자동 업데이트 확인",
    L"[관리자]",
    L"[일반 권한]",
    L"업데이트",
    L"업데이트 확인",
    L"지금 업데이트",
    L"GitHub 열기",
    L"트레이로 숨기기",
    L"종료",

    L"현재 버전: v%s",
    L"최신 버전을 확인하는 중...",
    L"최신 버전입니다 (v%s)",
    L"새 버전 v%s 사용 가능!",
    L"업데이트 다운로드 및 검증 중...",
    L"업데이트 확인에 실패했습니다. 네트워크 상태를 확인해 주세요.",
    L"SHA-256 무결성 검증에 실패해 업데이트를 중단했습니다.",
    L"현재 폴더에 쓰기 권한이 없습니다. GitHub에서 직접 받거나 관리자 권한으로 실행해 주세요.",
    L"업데이트를 적용하고 재시작하는 중...",
    L"v%s 업데이트가 완료되었습니다.",

    L"실행 중인 앱 선택",
    L"예외로 등록할 앱을 선택하세요 (더블클릭으로 즉시 추가).",
    L"새로고침",
    L"추가",
    L"취소",

    L"ClickTab — 활성 (좌+우클릭 Alt-Tab)",
    L"ClickTab — 일시정지됨",
    L"설정 열기",
    L"활성화",
    L"업데이트 확인",
    L"종료",

    L"실행 파일 (*.exe)",
    L"관리자 권한 전환",
    L"관리자 권한 모드를 적용하려면 ClickTab을 관리자 권한으로 다시 시작할까요?\n(Windows 시작 시 자동 실행과 함께 사용하면 UAC 창 없이 실행됩니다.)",
    L"Windows 시작 프로그램 등록을 업데이트하지 못했습니다.\n관리자 권한 모드의 작업 스케줄러 등록은 관리자 권한에서 실행해야 합니다.",
};

const Strings kEnStrings = {
    L"ClickTab Settings",
    L"Hold Left-Click + Right-Click for Alt-Tab  |  Use Mouse Wheel to navigate windows",
    L"Enable Mouse Alt-Tab",
    L"Language:",
    L"Auto (System)",
    L"한국어",
    L"English",
    L"Excluded Apps (.exe) — gesture is disabled in these apps",
    L"Executable (.exe)",
    L"Window Title",
    L"Add Running App...",
    L"Browse .exe...",
    L"Remove Selected",
    L"System Options",
    L"Auto-disable in Windows-recognized games (Game Mode / D3D)",
    L"Start with Windows",
    L"Run as Administrator (works over elevated windows)",
    L"Check for updates on startup",
    L"[Admin]",
    L"[Standard]",
    L"Updates",
    L"Check Updates",
    L"Update Now",
    L"Open GitHub",
    L"Minimize to Tray",
    L"Exit",

    L"Current version: v%s",
    L"Checking for updates...",
    L"You are up to date (v%s)",
    L"New version v%s available!",
    L"Downloading and verifying update...",
    L"Failed to check for updates. Please verify your network connection.",
    L"SHA-256 verification failed. Update aborted for safety.",
    L"No write permission in the current folder. Download from GitHub or run as Admin.",
    L"Applying update and restarting...",
    L"Updated to v%s successfully.",

    L"Select Running App",
    L"Select an app to exclude (double-click to add immediately).",
    L"Refresh",
    L"Add",
    L"Cancel",

    L"ClickTab — Active (LMB+RMB Alt-Tab)",
    L"ClickTab — Paused",
    L"Open Settings",
    L"Enabled",
    L"Check for Updates",
    L"Exit",

    L"Executable Files (*.exe)",
    L"Elevation Required",
    L"Restart ClickTab as Administrator now to apply Admin mode?\n(When combined with Start with Windows, it launches without a UAC prompt.)",
    L"Failed to update Windows startup registration.\nScheduled Task registration for Admin mode requires running as Administrator.",
};

} // namespace

bool ResolveIsKorean(LanguageSetting setting) {
    if (setting == LanguageSetting::Ko) return true;
    if (setting == LanguageSetting::En) return false;
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_KOREAN;
}

const Strings& GetStrings(LanguageSetting setting) {
    return ResolveIsKorean(setting) ? kKoStrings : kEnStrings;
}

} // namespace clicktab
