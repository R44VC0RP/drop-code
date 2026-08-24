#pragma once

#include <windows.h>

// Returns the saved window only when hiding DropCode should restore focus.
[[nodiscard]] HWND selectWindowToRestoreAfterHide(
    HWND dropDownWindow,
    HWND foregroundWindow,
    HWND previousForegroundWindow) noexcept;
