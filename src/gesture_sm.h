#pragma once

namespace clicktab {

enum class HookDecision {
    PassThrough,
    Swallow,
};

enum class GestureAction {
    None,
    OpenSwitcher,    // Alt down, Tab tap
    NextWindow,      // Tab tap (Alt held)
    PrevWindow,      // Shift down, Tab tap, Shift up (Alt held)
    ConfirmSwitcher, // Alt up
    CancelSwitcher,  // Alt up (on Esc or forced safety release)
};

struct GestureResult {
    HookDecision decision = HookDecision::PassThrough;
    GestureAction action = GestureAction::None;
};

// Pure state machine mirroring alttabxp.exe (~LButton & RButton::AltTab)
// with mouse wheel navigation while the switcher is open.
class GestureStateMachine {
public:
    GestureResult OnLButtonDown() {
        lbutton_down_ = true;
        return { HookDecision::PassThrough, GestureAction::None };
    }

    GestureResult OnRButtonDown(bool enabled, bool excluded) {
        if (!lbutton_down_) {
            return { HookDecision::PassThrough, GestureAction::None };
        }
        if (!switcher_active_) {
            if (!enabled || excluded) {
                return { HookDecision::PassThrough, GestureAction::None };
            }
            switcher_active_ = true;
            swallow_rbutton_up_ = true;
            return { HookDecision::Swallow, GestureAction::OpenSwitcher };
        }
        swallow_rbutton_up_ = true;
        return { HookDecision::Swallow, GestureAction::NextWindow };
    }

    GestureResult OnRButtonUp() {
        if (swallow_rbutton_up_) {
            swallow_rbutton_up_ = false;
            return { HookDecision::Swallow, GestureAction::None };
        }
        return { HookDecision::PassThrough, GestureAction::None };
    }

    GestureResult OnWheel(int delta) {
        if (!switcher_active_ || delta == 0) {
            return { HookDecision::PassThrough, GestureAction::None };
        }
        if (delta > 0) {
            return { HookDecision::Swallow, GestureAction::PrevWindow };
        }
        return { HookDecision::Swallow, GestureAction::NextWindow };
    }

    GestureResult OnLButtonUp() {
        lbutton_down_ = false;
        if (switcher_active_) {
            switcher_active_ = false;
            return { HookDecision::PassThrough, GestureAction::ConfirmSwitcher };
        }
        return { HookDecision::PassThrough, GestureAction::None };
    }

    GestureResult OnEscapeDown() {
        if (switcher_active_) {
            switcher_active_ = false;
            return { HookDecision::PassThrough, GestureAction::CancelSwitcher };
        }
        return { HookDecision::PassThrough, GestureAction::None };
    }

    GestureResult ForceRelease() {
        const bool was_active = switcher_active_;
        switcher_active_ = false;
        lbutton_down_ = false;
        swallow_rbutton_up_ = false;
        if (was_active) {
            return { HookDecision::PassThrough, GestureAction::CancelSwitcher };
        }
        return { HookDecision::PassThrough, GestureAction::None };
    }

    bool IsSwitcherActive() const { return switcher_active_; }
    bool IsLButtonDown() const { return lbutton_down_; }

private:
    bool lbutton_down_ = false;
    bool switcher_active_ = false;
    bool swallow_rbutton_up_ = false;
};

} // namespace clicktab
