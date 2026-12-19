#include "config.h"
#include "exclusion.h"
#include "gesture_sm.h"
#include "updater.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        ++g_failures;
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

void TestGestureStateMachine() {
    using namespace clicktab;

    // 1. Normal left click passes through
    {
        GestureStateMachine sm;
        auto r1 = sm.OnLButtonDown();
        CHECK(r1.decision == HookDecision::PassThrough);
        CHECK(r1.action == GestureAction::None);
        CHECK(sm.IsLButtonDown());
        auto r2 = sm.OnLButtonUp();
        CHECK(r2.decision == HookDecision::PassThrough);
        CHECK(r2.action == GestureAction::None);
        CHECK(!sm.IsLButtonDown());
    }

    // 2. Normal right click (without LMB) passes through
    {
        GestureStateMachine sm;
        auto r1 = sm.OnRButtonDown(true, false);
        CHECK(r1.decision == HookDecision::PassThrough);
        CHECK(r1.action == GestureAction::None);
        auto r2 = sm.OnRButtonUp();
        CHECK(r2.decision == HookDecision::PassThrough);
    }

    // 3. LMB hold + RMB open -> RMB next -> Wheel up prev -> Wheel down next -> LMB up confirm
    {
        GestureStateMachine sm;
        CHECK(sm.OnLButtonDown().decision == HookDecision::PassThrough);

        auto r_open = sm.OnRButtonDown(true, false);
        CHECK(r_open.decision == HookDecision::Swallow);
        CHECK(r_open.action == GestureAction::OpenSwitcher);
        CHECK(sm.IsSwitcherActive());

        auto r_up1 = sm.OnRButtonUp();
        CHECK(r_up1.decision == HookDecision::Swallow);
        CHECK(r_up1.action == GestureAction::None);

        auto r_next = sm.OnRButtonDown(true, false);
        CHECK(r_next.decision == HookDecision::Swallow);
        CHECK(r_next.action == GestureAction::NextWindow);

        CHECK(sm.OnRButtonUp().decision == HookDecision::Swallow);

        auto r_wheel_up = sm.OnWheel(120);
        CHECK(r_wheel_up.decision == HookDecision::Swallow);
        CHECK(r_wheel_up.action == GestureAction::PrevWindow);

        auto r_wheel_down = sm.OnWheel(-120);
        CHECK(r_wheel_down.decision == HookDecision::Swallow);
        CHECK(r_wheel_down.action == GestureAction::NextWindow);

        auto r_wheel_zero = sm.OnWheel(0);
        CHECK(r_wheel_zero.decision == HookDecision::PassThrough);

        auto r_confirm = sm.OnLButtonUp();
        CHECK(r_confirm.decision == HookDecision::PassThrough);
        CHECK(r_confirm.action == GestureAction::ConfirmSwitcher);
        CHECK(!sm.IsSwitcherActive());
        CHECK(!sm.IsLButtonDown());
    }

    // 4. Wheel without active switcher passes through
    {
        GestureStateMachine sm;
        CHECK(sm.OnWheel(120).decision == HookDecision::PassThrough);
        sm.OnLButtonDown();
        CHECK(sm.OnWheel(-120).decision == HookDecision::PassThrough);
    }

    // 5. Excluded app passes through
    {
        GestureStateMachine sm;
        sm.OnLButtonDown();
        auto r = sm.OnRButtonDown(true, true);
        CHECK(r.decision == HookDecision::PassThrough);
        CHECK(r.action == GestureAction::None);
        CHECK(!sm.IsSwitcherActive());
        CHECK(sm.OnRButtonUp().decision == HookDecision::PassThrough);
    }

    // 6. Disabled/paused passes through
    {
        GestureStateMachine sm;
        sm.OnLButtonDown();
        auto r = sm.OnRButtonDown(false, false);
        CHECK(r.decision == HookDecision::PassThrough);
        CHECK(!sm.IsSwitcherActive());
    }

    // 7. Escape cancels active switcher and releases Alt
    {
        GestureStateMachine sm;
        sm.OnLButtonDown();
        sm.OnRButtonDown(true, false);
        CHECK(sm.IsSwitcherActive());
        auto esc = sm.OnEscapeDown();
        CHECK(esc.decision == HookDecision::PassThrough);
        CHECK(esc.action == GestureAction::CancelSwitcher);
        CHECK(!sm.IsSwitcherActive());
        // LMB up after escape should NOT send another Alt Up
        auto up = sm.OnLButtonUp();
        CHECK(up.action == GestureAction::None);
    }

    // 8. ForceRelease resets all state and cancels active switcher
    {
        GestureStateMachine sm;
        sm.OnLButtonDown();
        sm.OnRButtonDown(true, false);
        auto rel = sm.ForceRelease();
        CHECK(rel.action == GestureAction::CancelSwitcher);
        CHECK(!sm.IsSwitcherActive());
        CHECK(!sm.IsLButtonDown());
        CHECK(sm.ForceRelease().action == GestureAction::None);
    }
}

void TestUpdaterHelpers() {
    using namespace clicktab;

    CHECK(CompareSemVer("1.0.0", "1.0.0") == 0);
    CHECK(CompareSemVer("v1.0.0", "1.0.0") == 0);
    CHECK(CompareSemVer("v1.0.1", "v1.0.0") > 0);
    CHECK(CompareSemVer("v1.2.0", "v1.10.0") < 0);
    CHECK(CompareSemVer("v2.0.0", "1.9.9") > 0);

    const std::string sample_json = R"json({
  "tag_name": "v1.2.3",
  "html_url": "https://github.com/june58-mine/ClickTab/releases/tag/v1.2.3",
  "assets": [
    {
      "name": "ClickTab.exe",
      "browser_download_url": "https://github.com/june58-mine/ClickTab/releases/download/v1.2.3/ClickTab.exe"
    },
    {
      "name": "SHA256SUMS.txt",
      "browser_download_url": "https://github.com/june58-mine/ClickTab/releases/download/v1.2.3/SHA256SUMS.txt"
    }
  ]
})json";

    ReleaseInfo rel = ParseReleaseJson(sample_json);
    CHECK(rel.valid);
    CHECK(rel.tag_name == "v1.2.3");
    CHECK(rel.html_url == "https://github.com/june58-mine/ClickTab/releases/tag/v1.2.3");
    CHECK(rel.exe_download_url == "https://github.com/june58-mine/ClickTab/releases/download/v1.2.3/ClickTab.exe");
    CHECK(rel.sha256_download_url == "https://github.com/june58-mine/ClickTab/releases/download/v1.2.3/SHA256SUMS.txt");

    const std::string sums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  other.bin\r\n"
        "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789 *ClickTab.exe\r\n";
    CHECK(ParseSha256ForAsset(sums, "ClickTab.exe") ==
          "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
    CHECK(ParseSha256ForAsset(sums, "missing.exe").empty());

    // Known SHA-256 of "abc" = ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
    wchar_t temp_dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp_dir);
    std::wstring tmp_file = std::wstring(temp_dir) + L"clicktab_sha_test.bin";
    HANDLE h = CreateFileW(tmp_file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, "abc", 3, &w, nullptr);
        CloseHandle(h);
        CHECK(ComputeFileSha256(tmp_file) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        DeleteFileW(tmp_file.c_str());
    }
}

void TestConfigAndExclusion() {
    using namespace clicktab;

    CHECK(ExclusionFilter::NormalizeExeName(L"  C:\\Games\\Valorant\\VALORANT-Win64-Shipping.exe  ") ==
          L"valorant-win64-shipping.exe");
    CHECK(ExclusionFilter::NormalizeExeName(L"cs2.EXE") == L"cs2.exe");

    ExclusionFilter filter;
    filter.SetExcludedApps({ L"CS2.exe", L"C:\\Path\\Game.EXE" });
    CHECK(filter.IsExeNameExcluded(L"cs2.exe"));
    CHECK(filter.IsExeNameExcluded(L"game.exe"));
    CHECK(!filter.IsExeNameExcluded(L"notepad.exe"));

    // Windows-recognized game auto-exclusion
    filter.SetWindowsGameListForTest({ L"C:\\Games\\Cyberpunk2077.exe" });
    filter.SetAutoExcludeWindowsGames(true);
    CHECK(filter.IsExeNameExcluded(L"cyberpunk2077.exe"));
    CHECK(filter.GetExcludedAppsSorted().size() == 2); // manual list unchanged
    filter.SetAutoExcludeWindowsGames(false);
    CHECK(!filter.IsExeNameExcluded(L"cyberpunk2077.exe"));
    CHECK(filter.IsExeNameExcluded(L"cs2.exe")); // manual still excluded

    // Live GameConfigStore query should succeed cleanly without throwing
    (void)ExclusionFilter::QueryWindowsGameConfigStoreExes();

    wchar_t temp_dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp_dir);
    std::wstring cfg_path = std::wstring(temp_dir) + L"ClickTab_test_cfg\\config.ini";

    AppConfig out;
    out.enabled = false;
    out.language = LanguageSetting::Ko;
    out.start_with_windows = true;
    out.run_as_admin = true;
    out.auto_check_updates = false;
    out.auto_exclude_windows_games = false;
    out.excluded_apps = { L"C:\\Games\\VALORANT.EXE", L"cs2.exe", L"CS2.EXE" };

    CHECK(SaveConfig(cfg_path, out));
    AppConfig in = LoadConfig(cfg_path);
    CHECK(in.enabled == false);
    CHECK(in.language == LanguageSetting::Ko);
    CHECK(in.start_with_windows == true);
    CHECK(in.run_as_admin == true);
    CHECK(in.auto_check_updates == false);
    CHECK(in.auto_exclude_windows_games == false);
    CHECK(in.excluded_apps.size() == 2);
    CHECK(in.excluded_apps[0] == L"cs2.exe");
    CHECK(in.excluded_apps[1] == L"valorant.exe");

    DeleteFileW(cfg_path.c_str());

    // Upgrade compatibility: v1.0.0 config without auto_exclude_windows_games defaults to true
    HANDLE hLegacy = CreateFileW(cfg_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(hLegacy != INVALID_HANDLE_VALUE);
    if (hLegacy != INVALID_HANDLE_VALUE) {
        const char* legacy_ini = "[Settings]\r\nenabled=1\r\n";
        DWORD w = 0;
        WriteFile(hLegacy, legacy_ini, static_cast<DWORD>(strlen(legacy_ini)), &w, nullptr);
        CloseHandle(hLegacy);
        AppConfig upgraded = LoadConfig(cfg_path);
        CHECK(upgraded.auto_exclude_windows_games == true);
    }

    DeleteFileW(cfg_path.c_str());
    RemoveDirectoryW((std::wstring(temp_dir) + L"ClickTab_test_cfg").c_str());
}

} // namespace

int main() {
    TestGestureStateMachine();
    TestUpdaterHelpers();
    TestConfigAndExclusion();

    if (g_failures == 0) {
        std::printf("ALL CLICKTAB TESTS PASSED\n");
        return 0;
    }
    std::fprintf(stderr, "%d test check(s) FAILED\n", g_failures);
    return 1;
}
