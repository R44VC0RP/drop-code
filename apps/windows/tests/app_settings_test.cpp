#include "../src/app_settings.h"

#include <iostream>

namespace {

bool check(bool condition, const char* message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

bool parsesConfiguredHotkeys() {
    const auto backtick = GlobalHotkey::parse(L"Ctrl+`");
    const auto functionKey = GlobalHotkey::parse(L"Ctrl+Shift+F12");
    return check(
               backtick.has_value() &&
                   backtick->modifiers == MOD_CONTROL &&
                   backtick->virtualKey == VK_OEM_3,
               "Ctrl+` must parse as the default hotkey") &&
        check(
               functionKey.has_value() &&
                   functionKey->modifiers == (MOD_CONTROL | MOD_SHIFT) &&
                   functionKey->virtualKey == VK_F12,
               "named modifiers and function keys must parse");
}

bool rejectsAmbiguousHotkeys() {
    return check(
               !GlobalHotkey::parse(L"F1").has_value(),
               "a global hotkey must include a modifier") &&
        check(
               !GlobalHotkey::parse(L"Ctrl+A+B").has_value(),
               "a global hotkey must contain exactly one key") &&
        check(
               !GlobalHotkey::parse(L"Ctrl+Unknown").has_value(),
               "unknown keys must be rejected");
}

bool capturesAndFormatsHotkeys() {
    const auto hotkey = GlobalHotkey::fromKeyPress(
        VK_F12, MOD_CONTROL | MOD_SHIFT);
    return check(
               hotkey.has_value() &&
                   hotkey->displayText() == L"Ctrl+Shift+F12",
               "captured hotkeys must use the persisted display format") &&
        check(
               !GlobalHotkey::fromKeyPress(VK_ESCAPE, MOD_CONTROL).has_value(),
               "unsupported captured keys must be rejected") &&
        check(
               !GlobalHotkey::fromKeyPress(L'A', 0).has_value(),
               "captured hotkeys must include a modifier");
}

} // namespace

int main() {
    return parsesConfiguredHotkeys() && rejectsAmbiguousHotkeys() &&
            capturesAndFormatsHotkeys()
        ? 0
        : 1;
}
