#pragma once

#include <windows.h>

namespace clicktab {

class ExclusionFilter;

class HookEngine {
public:
    bool Install(HINSTANCE hInstance, ExclusionFilter* filter);
    void Uninstall();

    void SetEnabled(bool enabled);
    bool IsEnabled() const { return enabled_; }

    void ForceRelease();

private:
    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static void ExecuteAction(int action);

    HHOOK mouse_hook_ = nullptr;
    HHOOK keyboard_hook_ = nullptr;
    bool enabled_ = true;
};

} // namespace clicktab
