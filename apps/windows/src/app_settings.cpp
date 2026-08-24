#include "app_settings.h"

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <utility>

namespace {

constexpr wchar_t settingsRegistryKey[] = L"Software\\DropCodeNative";

std::uint32_t loadDword(const wchar_t* name, std::uint32_t fallback) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            settingsRegistryKey,
            name,
            RRF_RT_REG_DWORD,
            nullptr,
            &value,
            &size) == ERROR_SUCCESS &&
        size == sizeof(value)) {
        return value;
    }
    return fallback;
}

std::wstring loadString(
    const wchar_t* name,
    const wchar_t* fallback,
    bool allowEmpty = false) {
    DWORD size = 0;
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            settingsRegistryKey,
            name,
            RRF_RT_REG_SZ,
            nullptr,
            nullptr,
            &size) != ERROR_SUCCESS ||
        size < sizeof(wchar_t)) {
        return fallback;
    }

    std::wstring value(size / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            settingsRegistryKey,
            name,
            RRF_RT_REG_SZ,
            nullptr,
            value.data(),
            &size) != ERROR_SUCCESS) {
        return fallback;
    }
    value.resize(std::char_traits<wchar_t>::length(value.c_str()));
    return value.empty() && !allowEmpty ? fallback : value;
}

std::optional<std::wstring> environmentValue(const wchar_t* name) {
    const DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length <= 1) return std::nullopt;

    std::wstring value(length, L'\0');
    const DWORD copied = GetEnvironmentVariableW(name, value.data(), length);
    if (copied == 0 || copied >= length) return std::nullopt;
    value.resize(copied);
    return value;
}

void saveDword(const wchar_t* name, std::uint32_t value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            settingsRegistryKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_SET_VALUE,
            nullptr,
            &key,
            nullptr) != ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(
        key,
        name,
        0,
        REG_DWORD,
        reinterpret_cast<const BYTE*>(&value),
        sizeof(value));
    RegCloseKey(key);
}

void saveString(const wchar_t* name, const std::wstring& value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            settingsRegistryKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_SET_VALUE,
            nullptr,
            &key,
            nullptr) != ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(
        key,
        name,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

std::wstring uppercase(std::wstring_view value) {
    std::wstring result(value);
    std::transform(result.begin(), result.end(), result.begin(), [](wchar_t character) {
        return static_cast<wchar_t>(std::towupper(character));
    });
    return result;
}

std::optional<UINT> parseVirtualKey(std::wstring_view token) {
    const std::wstring key = uppercase(token);
    if (key == L"`" || key == L"BACKTICK") return VK_OEM_3;
    if (key == L"SPACE") return VK_SPACE;
    if (key.size() == 1 &&
        ((key[0] >= L'A' && key[0] <= L'Z') ||
         (key[0] >= L'0' && key[0] <= L'9'))) {
        return static_cast<UINT>(key[0]);
    }
    if (key.size() >= 2 && key[0] == L'F') {
        wchar_t* end = nullptr;
        const long number = std::wcstol(key.c_str() + 1, &end, 10);
        if (*end == L'\0' && number >= 1 && number <= 24) {
            return VK_F1 + static_cast<UINT>(number - 1);
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<GlobalHotkey> GlobalHotkey::parse(std::wstring_view text) {
    UINT modifiers = 0;
    std::optional<UINT> virtualKey;
    std::size_t start = 0;

    while (start <= text.size()) {
        const std::size_t separator = text.find(L'+', start);
        const std::size_t end = separator == std::wstring_view::npos
            ? text.size()
            : separator;
        const std::wstring token = uppercase(text.substr(start, end - start));
        if (token == L"CTRL" || token == L"CONTROL") {
            modifiers |= MOD_CONTROL;
        } else if (token == L"ALT") {
            modifiers |= MOD_ALT;
        } else if (token == L"SHIFT") {
            modifiers |= MOD_SHIFT;
        } else if (token == L"WIN" || token == L"WINDOWS") {
            modifiers |= MOD_WIN;
        } else if (!virtualKey.has_value()) {
            virtualKey = parseVirtualKey(token);
            if (!virtualKey.has_value()) return std::nullopt;
        } else {
            return std::nullopt;
        }

        if (separator == std::wstring_view::npos) break;
        start = separator + 1;
    }

    if (modifiers == 0 || !virtualKey.has_value()) return std::nullopt;
    return GlobalHotkey{modifiers, *virtualKey};
}

std::optional<GlobalHotkey> GlobalHotkey::fromKeyPress(
    UINT virtualKey,
    UINT modifiers) {
    if (modifiers == 0) return std::nullopt;
    if ((virtualKey >= L'A' && virtualKey <= L'Z') ||
        (virtualKey >= L'0' && virtualKey <= L'9') ||
        virtualKey == VK_SPACE || virtualKey == VK_OEM_3 ||
        (virtualKey >= VK_F1 && virtualKey <= VK_F24)) {
        return GlobalHotkey{modifiers, virtualKey};
    }
    return std::nullopt;
}

std::wstring GlobalHotkey::displayText() const {
    std::wstring result;
    if ((modifiers & MOD_CONTROL) != 0) result += L"Ctrl+";
    if ((modifiers & MOD_ALT) != 0) result += L"Alt+";
    if ((modifiers & MOD_SHIFT) != 0) result += L"Shift+";
    if ((modifiers & MOD_WIN) != 0) result += L"Win+";

    if (virtualKey == VK_SPACE) return result + L"Space";
    if (virtualKey == VK_OEM_3) return result + L"Backtick";
    if (virtualKey >= VK_F1 && virtualKey <= VK_F24) {
        return result + L"F" +
            std::to_wstring(virtualKey - VK_F1 + 1);
    }
    return result + static_cast<wchar_t>(virtualKey);
}

AppSettings AppSettings::load() {
    AppSettings settings;
    settings.opacityPercent_ =
        std::clamp(loadDword(L"OpacityPercent", 90U), 40U, 100U);
    settings.panelWidthPercent_ =
        std::clamp(loadDword(L"PanelWidthPercent", 100U), 20U, 100U);
    settings.panelHeightPercent_ =
        std::clamp(loadDword(L"PanelHeightPercent", 40U), 10U, 90U);
    settings.launchOnStart_ = loadDword(L"LaunchOnStart", 1U) != 0;
    settings.allowTerminalClipboardWrite_ =
        loadDword(L"AllowTerminalClipboardWrite", 0U) != 0;
    settings.launcherCommand_ = environmentValue(L"DROPCODE_LAUNCHER_CMD")
        .value_or(loadString(L"LauncherCommand", L"opencode", true));
    settings.childCommand_ = environmentValue(L"SHELL_CMD")
        .value_or(loadString(L"ShellCmd", L"pwsh.exe -NoLogo"));

    const std::wstring hotkeyText = environmentValue(L"DROPCODE_HOTKEY")
        .value_or(loadString(L"ToggleHotkey", L"Ctrl+`"));
    if (const auto hotkey = GlobalHotkey::parse(hotkeyText)) {
        settings.toggleHotkey_ = *hotkey;
        settings.toggleHotkeyText_ = hotkeyText;
    }
    return settings;
}

std::uint32_t AppSettings::opacityPercent() const noexcept { return opacityPercent_; }
std::uint32_t AppSettings::panelWidthPercent() const noexcept { return panelWidthPercent_; }
std::uint32_t AppSettings::panelHeightPercent() const noexcept { return panelHeightPercent_; }
bool AppSettings::launchOnStart() const noexcept { return launchOnStart_; }
bool AppSettings::allowTerminalClipboardWrite() const noexcept {
    return allowTerminalClipboardWrite_;
}
const std::wstring& AppSettings::launcherCommand() const noexcept { return launcherCommand_; }
const std::wstring& AppSettings::childCommand() const noexcept { return childCommand_; }
const GlobalHotkey& AppSettings::toggleHotkey() const noexcept { return toggleHotkey_; }
const std::wstring& AppSettings::toggleHotkeyText() const noexcept {
    return toggleHotkeyText_;
}

void AppSettings::setOpacityPercent(std::uint32_t value) {
    opacityPercent_ = std::clamp(value, 40U, 100U);
    saveDword(L"OpacityPercent", opacityPercent_);
}

void AppSettings::setPanelSizePercent(std::uint32_t width, std::uint32_t height) {
    panelWidthPercent_ = std::clamp(width, 20U, 100U);
    panelHeightPercent_ = std::clamp(height, 10U, 90U);
    saveDword(L"PanelWidthPercent", panelWidthPercent_);
    saveDword(L"PanelHeightPercent", panelHeightPercent_);
}

void AppSettings::setLauncherCommand(std::wstring value) {
    launcherCommand_ = std::move(value);
    saveString(L"LauncherCommand", launcherCommand_);
}

bool AppSettings::setToggleHotkey(std::wstring value) {
    const auto hotkey = GlobalHotkey::parse(value);
    if (!hotkey.has_value()) return false;
    toggleHotkey_ = *hotkey;
    toggleHotkeyText_ = std::move(value);
    saveString(L"ToggleHotkey", toggleHotkeyText_);
    return true;
}
