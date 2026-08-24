#pragma once

#include "app_settings.h"
#include "conpty_session.h"
#include "directwrite_terminal_renderer.h"
#include "ghostty_terminal.h"

#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

class DropDownWindow final {
public:
    explicit DropDownWindow(HINSTANCE instance);
    ~DropDownWindow();

    DropDownWindow(const DropDownWindow&) = delete;
    DropDownWindow& operator=(const DropDownWindow&) = delete;

    int run();

private:
    static LRESULT CALLBACK windowProcedure(
        HWND window,
        UINT message,
        WPARAM wParam,
        LPARAM lParam);

    LRESULT handleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessageInner(UINT message, WPARAM wParam, LPARAM lParam);
    [[nodiscard]] UINT hitTestResizeBorder(LPARAM lParam);
    void beginCenteredResize();
    void applyCenteredResize(WPARAM sizingEdge, LPARAM proposedRect);
    void savePanelSize();
    void toggleVisibility();
    void beginHotkeyGesture();
    void finishHotkeyGesture();
    [[nodiscard]] bool isToggleHotkeyPressed() const;
    void showOnActiveMonitor();
    void hideAndRestoreFocus();
    void stepSlideAnimation();
    void createTrayIcon();
    void addTrayIcon();
    void removeTrayIcon() noexcept;
    void showTrayMenu();
    void configureLauncherCommand();
    void configureToggleHotkey();
    void restartShell();
    void stopSession() noexcept;
    void scheduleSessionRestart();
    void quitApplication();
    void createSession();
    void writeToSession(const std::uint8_t* bytes, std::size_t length);
    void writeRawToPty(const std::uint8_t* bytes, std::size_t length);
    void onSessionExit();

    // Ghostty effect trampolines (invoked during vt_write on the UI thread).
    static void ptyWriteCallback(
        GhosttyTerminal terminal,
        void* userdata,
        const std::uint8_t* data,
        std::size_t length);
    static void bellCallback(GhosttyTerminal terminal, void* userdata);
    static void titleChangedCallback(GhosttyTerminal terminal, void* userdata);
    static void desktopNotificationCallback(
        GhosttyTerminal terminal,
        void* userdata,
        const GhosttyTerminalDesktopNotification* notification);
    static GhosttyClipboardWriteResult clipboardWriteCallback(
        GhosttyTerminal terminal,
        void* userdata,
        const GhosttyClipboardWrite* write);
    void applyOpacity(std::uint32_t opacityPercent);
    [[nodiscard]] bool copySelectionToClipboard();
    void paintTerminal();
    void resizeTerminal();
    void writeCharacter(wchar_t character);
    bool writeSpecialKey(WPARAM virtualKey, LPARAM keyData);
    void updateMouseSelection(LPARAM mousePosition, bool begin);
    [[nodiscard]] std::string hyperlinkAtPosition(int x, int y);
    [[nodiscard]] bool openHyperlinkAtPosition(int x, int y);
    [[nodiscard]] bool forwardMouseEvent(
        GhosttyMouseAction action,
        bool hasButton,
        GhosttyMouseButton button,
        int x,
        int y);
    void pasteClipboard();

    enum SlideDirection { none, down, up };

    HINSTANCE instance_;
    HWND window_ = nullptr;
    HWND previousForegroundWindow_ = nullptr;
    GhosttyTerminalState terminal_{120, 36};
    std::unique_ptr<ConPtySession> session_;
    std::unique_ptr<DirectWriteTerminalRenderer> renderer_;
    NOTIFYICONDATAW trayIcon_{};
    UINT taskbarCreatedMessage_ = 0;
    RECT slideTargetRect_{};
    RECT resizeStartRect_{};
    POINT resizeCenter_{};
    SlideDirection slideDirection_ = none;
    AppSettings settings_;
    std::mutex sessionMutex_;
    std::mutex terminalOutputMutex_;
    std::vector<std::uint8_t> pendingTerminalOutput_;
    wchar_t pendingHighSurrogate_ = 0;
    int cellWidth_ = 9;
    int cellHeight_ = 18;
    float cellPitchX_ = 9.0F;
    float cellPitchY_ = 18.0F;
    bool selecting_ = false;
    bool reportingLeftMouse_ = false;
    bool reportingRightMouse_ = false;
    std::uint16_t selectionDownColumn_ = 0;
    std::uint16_t selectionDownRow_ = 0;
    std::uint16_t terminalColumns_ = 120;
    std::uint16_t terminalRows_ = 36;
    std::uint32_t sessionGeneration_ = 0;
    std::uint32_t automaticRestartCount_ = 0;
    ULONGLONG sessionStartedTick_ = 0;
    ULONGLONG hotkeyPressedTick_ = 0;
    bool suppressNextChar_ = false;
    bool forceRepaintOnShow_ = false;
    bool hotkeyGestureActive_ = false;
    bool hotkeyGestureStartedVisible_ = false;
    std::optional<TerminalRenderFrame> lastFrame_;
    std::atomic<bool> repaintScheduled_{false};
};
