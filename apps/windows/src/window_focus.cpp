#include "window_focus.h"

HWND selectWindowToRestoreAfterHide(
    HWND dropDownWindow,
    HWND foregroundWindow,
    HWND previousForegroundWindow) noexcept {
    if (foregroundWindow != dropDownWindow ||
        previousForegroundWindow == dropDownWindow) {
        return nullptr;
    }
    return previousForegroundWindow;
}
