#include "hook.h"
#include "exclusion.h"
#include "gesture_sm.h"

#include <cstdint>

namespace clicktab {

namespace {

constexpr ULONG_PTR kClickTabExtraInfo = 0x43544142u; // "CTAB"

GestureStateMachine g_sm;
ExclusionFilter* g_filter = nullptr;
HHOOK g_mouse_hook = nullptr;
HHOOK g_keyboard_hook = nullptr;
bool g_enabled = true;
bool g_alt_held = false;

INPUT MakeKeyInput(WORD vk, bool key_up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = key_up ? KEYEVENTF_KEYUP : 0;
    in.ki.dwExtraInfo = kClickTabExtraInfo;
    return in;
}

void SendGestureAction(GestureAction action) {
    switch (action) {
    case GestureAction::OpenSwitcher: {
        INPUT inputs[3] = {
            MakeKeyInput(VK_LMENU, false),
            MakeKeyInput(VK_TAB, false),
            MakeKeyInput(VK_TAB, true),
        };
        g_alt_held = true;
        SendInput(3, inputs, sizeof(INPUT));
        break;
    }
    case GestureAction::NextWindow: {
        INPUT inputs[2] = {
            MakeKeyInput(VK_TAB, false),
            MakeKeyInput(VK_TAB, true),
        };
        SendInput(2, inputs, sizeof(INPUT));
        break;
    }
    case GestureAction::PrevWindow: {
        INPUT inputs[4] = {
            MakeKeyInput(VK_LSHIFT, false),
            MakeKeyInput(VK_TAB, false),
            MakeKeyInput(VK_TAB, true),
            MakeKeyInput(VK_LSHIFT, true),
        };
        SendInput(4, inputs, sizeof(INPUT));
        break;
    }
    case GestureAction::ConfirmSwitcher:
    case GestureAction::CancelSwitcher: {
        if (g_alt_held) {
            INPUT input = MakeKeyInput(VK_LMENU, true);
            g_alt_held = false;
            SendInput(1, &input, sizeof(INPUT));
        }
        break;
    }
    case GestureAction::None:
        break;
    }
}

} // namespace

bool HookEngine::Install(HINSTANCE hInstance, ExclusionFilter* filter) {
    g_filter = filter;
    g_enabled = enabled_;

    if (!mouse_hook_) {
        mouse_hook_ = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, hInstance, 0);
        g_mouse_hook = mouse_hook_;
    }
    if (!keyboard_hook_) {
        keyboard_hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, hInstance, 0);
        g_keyboard_hook = keyboard_hook_;
    }
    return mouse_hook_ != nullptr && keyboard_hook_ != nullptr;
}

void HookEngine::Uninstall() {
    ForceRelease();
    if (mouse_hook_) {
        UnhookWindowsHookEx(mouse_hook_);
        mouse_hook_ = nullptr;
        g_mouse_hook = nullptr;
    }
    if (keyboard_hook_) {
        UnhookWindowsHookEx(keyboard_hook_);
        keyboard_hook_ = nullptr;
        g_keyboard_hook = nullptr;
    }
    g_filter = nullptr;
}

void HookEngine::SetEnabled(bool enabled) {
    enabled_ = enabled;
    g_enabled = enabled;
    if (!enabled) {
        ForceRelease();
    }
}

void HookEngine::ForceRelease() {
    const GestureResult res = g_sm.ForceRelease();
    if (res.action != GestureAction::None || g_alt_held) {
        SendGestureAction(GestureAction::CancelSwitcher);
    }
}

void HookEngine::ExecuteAction(int action) {
    SendGestureAction(static_cast<GestureAction>(action));
}

LRESULT CALLBACK HookEngine::LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(g_mouse_hook, nCode, wParam, lParam);
    }

    const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    if (info->flags & LLMHF_INJECTED) {
        return CallNextHookEx(g_mouse_hook, nCode, wParam, lParam);
    }

    // Safety guard: never allow Alt to remain stuck if LButton release was lost
    // (e.g., due to UAC secure desktop, lock screen, or elevated window focus).
    if (g_sm.IsSwitcherActive() && wParam != WM_LBUTTONUP && wParam != WM_LBUTTONDOWN) {
        if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0) {
            const GestureResult rel = g_sm.ForceRelease();
            if (rel.action != GestureAction::None || g_alt_held) {
                SendGestureAction(GestureAction::CancelSwitcher);
            }
        }
    }

    GestureResult res{};
    switch (wParam) {
    case WM_LBUTTONDOWN:
        res = g_sm.OnLButtonDown();
        break;
    case WM_LBUTTONUP:
        res = g_sm.OnLButtonUp();
        break;
    case WM_RBUTTONDOWN: {
        bool excluded = false;
        if (g_enabled && g_sm.IsLButtonDown() && !g_sm.IsSwitcherActive() && g_filter) {
            excluded = g_filter->IsExcludedAtPoint(info->pt);
        }
        res = g_sm.OnRButtonDown(g_enabled, excluded);
        break;
    }
    case WM_RBUTTONUP:
        res = g_sm.OnRButtonUp();
        break;
    case WM_MOUSEWHEEL: {
        const int delta = static_cast<short>(HIWORD(info->mouseData));
        res = g_sm.OnWheel(delta);
        break;
    }
    default:
        break;
    }

    if (res.action != GestureAction::None) {
        SendGestureAction(res.action);
    }
    if (res.decision == HookDecision::Swallow) {
        return 1;
    }
    return CallNextHookEx(g_mouse_hook, nCode, wParam, lParam);
}

LRESULT CALLBACK HookEngine::LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(g_keyboard_hook, nCode, wParam, lParam);
    }

    const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    if (info->dwExtraInfo == kClickTabExtraInfo) {
        return CallNextHookEx(g_keyboard_hook, nCode, wParam, lParam);
    }

    if ((wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) && info->vkCode == VK_ESCAPE) {
        const GestureResult res = g_sm.OnEscapeDown();
        if (res.action != GestureAction::None) {
            SendGestureAction(res.action);
        }
    }

    return CallNextHookEx(g_keyboard_hook, nCode, wParam, lParam);
}

} // namespace clicktab
