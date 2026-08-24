#pragma once

#include <windows.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

struct GlobalHotkey {
    UINT modifiers;
    UINT virtualKey;

    [[nodiscard]] static std::optional<GlobalHotkey> parse(
        std::wstring_view text);
    [[nodiscard]] static std::optional<GlobalHotkey> fromKeyPress(
        UINT virtualKey,
        UINT modifiers);
    [[nodiscard]] std::wstring displayText() const;
};

class AppSettings final {
public:
    [[nodiscard]] static AppSettings load();

    [[nodiscard]] std::uint32_t opacityPercent() const noexcept;
    [[nodiscard]] std::uint32_t panelWidthPercent() const noexcept;
    [[nodiscard]] std::uint32_t panelHeightPercent() const noexcept;
    [[nodiscard]] bool launchOnStart() const noexcept;
    [[nodiscard]] bool allowTerminalClipboardWrite() const noexcept;
    [[nodiscard]] const std::wstring& launcherCommand() const noexcept;
    [[nodiscard]] const std::wstring& childCommand() const noexcept;
    [[nodiscard]] const GlobalHotkey& toggleHotkey() const noexcept;
    [[nodiscard]] const std::wstring& toggleHotkeyText() const noexcept;

    void setOpacityPercent(std::uint32_t value);
    void setPanelSizePercent(std::uint32_t width, std::uint32_t height);
    void setLauncherCommand(std::wstring value);
    bool setToggleHotkey(std::wstring value);

private:
    std::uint32_t opacityPercent_ = 90;
    std::uint32_t panelWidthPercent_ = 100;
    std::uint32_t panelHeightPercent_ = 40;
    bool launchOnStart_ = true;
    bool allowTerminalClipboardWrite_ = false;
    std::wstring launcherCommand_ = L"opencode";
    std::wstring childCommand_ = L"pwsh.exe -NoLogo";
    GlobalHotkey toggleHotkey_{MOD_CONTROL, VK_OEM_3};
    std::wstring toggleHotkeyText_ = L"Ctrl+`";
};
