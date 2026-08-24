#include "../src/window_focus.h"

#include <cstdint>
#include <iostream>

namespace {

HWND fakeWindow(std::uintptr_t value) {
    return reinterpret_cast<HWND>(value);
}

bool check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
    }
    return condition;
}

bool restoresSavedWindowWhenDropDownOwnsForeground() {
    const HWND dropDown = fakeWindow(1);
    const HWND previous = fakeWindow(2);
    return check(
        selectWindowToRestoreAfterHide(dropDown, dropDown, previous) == previous,
        "hiding the foreground drop-down must restore the saved window");
}

bool leavesNewForegroundWindowActive() {
    const HWND dropDown = fakeWindow(1);
    const HWND previous = fakeWindow(2);
    const HWND newForeground = fakeWindow(3);
    return check(
        selectWindowToRestoreAfterHide(dropDown, newForeground, previous) == nullptr,
        "hiding must not replace a foreground app selected while DropCode was open");
}

} // namespace

int main() {
    const bool passed = restoresSavedWindowWhenDropDownOwnsForeground() &&
        leavesNewForegroundWindowActive();
    return passed ? 0 : 1;
}
