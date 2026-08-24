#include "dropdown_window.h"
#include "window_focus.h"
#include "resource.h"

#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <optional>
#include <cstdio>
#include <climits>
#include <cwchar>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr wchar_t windowClassName[] = L"DropCodeDropDownWindow";
constexpr wchar_t windowTitle[] = L"DropCode";
constexpr int toggleHotkeyId = 1;
constexpr UINT terminalOutputMessage = WM_APP + 1;
constexpr UINT trayCallbackMessage = WM_APP + 2;
constexpr UINT titleChangedMessage = WM_APP + 3;
constexpr UINT notificationMessage = WM_APP + 4;
constexpr UINT sessionExitedMessage = WM_APP + 5;
constexpr UINT_PTR slideAnimationTimerId = 2;
constexpr UINT_PTR sessionRestartTimerId = 3;
constexpr UINT_PTR hotkeyReleaseTimerId = 4;
constexpr UINT slideAnimationIntervalMs = 10;
constexpr UINT hotkeyReleasePollIntervalMs = 10;
constexpr ULONGLONG hotkeyHoldThresholdMs = 250;
constexpr UINT initialSessionRestartDelayMs = 250;
constexpr std::uint32_t maximumAutomaticRestarts = 6;
constexpr int trayMenuShowHide = 1;
constexpr int trayMenuRestartShell = 2;
constexpr int trayMenuQuit = 3;
constexpr int trayMenuLauncherCommand = 4;
constexpr int trayMenuToggleHotkey = 5;
constexpr int trayMenuOpacityBase = 16;
constexpr UINT opacityChoicesPercent[] = {40, 50, 60, 70, 80, 90, 100};
constexpr GUID trayIconGuid{
    0x6671f0f7,
    0x09dd,
    0x4af8,
    {0x8f, 0xef, 0x6f, 0x23, 0xa6, 0xba, 0xa0, 0xec}};
constexpr int resizeBorderPx = 6;
constexpr int minimumPanelWidth = 400;
constexpr int minimumPanelHeight = 220;

struct TextSettingDialog {
    const wchar_t* title;
    const wchar_t* prompt;
    std::wstring value;
    bool captureHotkey = false;
    WNDPROC originalValueProcedure = nullptr;
};

bool isModifierKey(UINT virtualKey) {
    return virtualKey == VK_CONTROL || virtualKey == VK_LCONTROL ||
        virtualKey == VK_RCONTROL || virtualKey == VK_MENU ||
        virtualKey == VK_LMENU || virtualKey == VK_RMENU ||
        virtualKey == VK_SHIFT || virtualKey == VK_LSHIFT ||
        virtualKey == VK_RSHIFT || virtualKey == VK_LWIN ||
        virtualKey == VK_RWIN;
}

UINT pressedHotkeyModifiers() {
    UINT modifiers = 0;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) modifiers |= MOD_CONTROL;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= MOD_ALT;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) modifiers |= MOD_SHIFT;
    if ((GetKeyState(VK_LWIN) & 0x8000) != 0 ||
        (GetKeyState(VK_RWIN) & 0x8000) != 0) {
        modifiers |= MOD_WIN;
    }
    return modifiers;
}

LRESULT CALLBACK hotkeyCaptureProcedure(
    HWND valueControl,
    UINT message,
    WPARAM wParam,
    LPARAM lParam) {
    auto* setting = reinterpret_cast<TextSettingDialog*>(
        GetWindowLongPtrW(valueControl, GWLP_USERDATA));
    if (setting == nullptr || setting->originalValueProcedure == nullptr) {
        return DefWindowProcW(valueControl, message, wParam, lParam);
    }
    if (message == WM_GETDLGCODE) {
        return DLGC_WANTALLKEYS;
    }
    if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) {
        const UINT virtualKey = static_cast<UINT>(wParam);
        if (virtualKey == VK_ESCAPE) {
            EndDialog(GetParent(valueControl), IDCANCEL);
            return 0;
        }
        if (virtualKey == VK_RETURN) {
            SendMessageW(GetParent(valueControl), WM_COMMAND, IDOK, 0);
            return 0;
        }
        if (!isModifierKey(virtualKey)) {
            if (const auto hotkey = GlobalHotkey::fromKeyPress(
                    virtualKey, pressedHotkeyModifiers())) {
                setting->value = hotkey->displayText();
                SetWindowTextW(valueControl, setting->value.c_str());
            } else {
                MessageBeep(MB_ICONWARNING);
            }
        }
        return 0;
    }
    if (message == WM_CHAR || message == WM_SYSCHAR) return 0;
    return CallWindowProcW(
        setting->originalValueProcedure,
        valueControl,
        message,
        wParam,
        lParam);
}

INT_PTR CALLBACK textSettingDialogProcedure(
    HWND dialog,
    UINT message,
    WPARAM wParam,
    LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* setting = reinterpret_cast<TextSettingDialog*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        SetWindowTextW(dialog, setting->title);
        SetDlgItemTextW(dialog, IDC_SETTING_PROMPT, setting->prompt);
        SetDlgItemTextW(dialog, IDC_SETTING_VALUE, setting->value.c_str());
        if (setting->captureHotkey) {
            HWND valueControl = GetDlgItem(dialog, IDC_SETTING_VALUE);
            SendMessageW(valueControl, EM_SETREADONLY, TRUE, 0);
            SetWindowLongPtrW(
                valueControl,
                GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(setting));
            setting->originalValueProcedure = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(
                    valueControl,
                    GWLP_WNDPROC,
                    reinterpret_cast<LONG_PTR>(hotkeyCaptureProcedure)));
        }
        SendDlgItemMessageW(
            dialog,
            IDC_SETTING_VALUE,
            EM_SETSEL,
            0,
            static_cast<LPARAM>(-1));
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;

    if (LOWORD(wParam) == IDOK) {
        auto* setting = reinterpret_cast<TextSettingDialog*>(
            GetWindowLongPtrW(dialog, DWLP_USER));
        const int length = GetWindowTextLengthW(
            GetDlgItem(dialog, IDC_SETTING_VALUE));
        std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
        GetDlgItemTextW(
            dialog,
            IDC_SETTING_VALUE,
            value.data(),
            length + 1);
        value.resize(static_cast<std::size_t>(length));
        setting->value = std::move(value);
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    if (LOWORD(wParam) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

void diagnosticsLog(const std::string& line) {
    char tempPath[MAX_PATH]{};
    if (GetTempPathA(MAX_PATH, tempPath) == 0) return;
    std::ofstream log(std::string(tempPath) + "dropcode.log",
                      std::ios::app);
    if (!log) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char stamp[32]{};
    snprintf(stamp, sizeof(stamp), "%02u:%02u:%02u.%03u ",
             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    log << stamp << line << "\n";
}

GhosttyMods currentModifiers() {
    GhosttyMods modifiers = 0;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) modifiers |= GHOSTTY_MODS_SHIFT;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) modifiers |= GHOSTTY_MODS_CTRL;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= GHOSTTY_MODS_ALT;
    if ((GetKeyState(VK_LWIN) & 0x8000) != 0 ||
        (GetKeyState(VK_RWIN) & 0x8000) != 0) {
        modifiers |= GHOSTTY_MODS_SUPER;
    }
    if ((GetKeyState(VK_CAPITAL) & 1) != 0) modifiers |= GHOSTTY_MODS_CAPS_LOCK;
    if ((GetKeyState(VK_NUMLOCK) & 1) != 0) modifiers |= GHOSTTY_MODS_NUM_LOCK;
    return modifiers;
}

bool writeUtf8Clipboard(HWND owner, std::string_view text) {
    const int wideLength = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        text.data(),
        static_cast<int>(text.size()),
        nullptr,
        0);
    if (wideLength < 0 || (wideLength == 0 && !text.empty())) return false;
    if (OpenClipboard(owner) == FALSE) return false;

    bool copied = false;
    if (EmptyClipboard() != FALSE) {
        HGLOBAL memory = GlobalAlloc(
            GMEM_MOVEABLE,
            static_cast<SIZE_T>(wideLength + 1) * sizeof(wchar_t));
        if (memory != nullptr) {
            auto* destination = static_cast<wchar_t*>(GlobalLock(memory));
            if (destination != nullptr) {
                if (wideLength > 0) {
                    MultiByteToWideChar(
                        CP_UTF8,
                        MB_ERR_INVALID_CHARS,
                        text.data(),
                        static_cast<int>(text.size()),
                        destination,
                        wideLength);
                }
                destination[wideLength] = L'\0';
                GlobalUnlock(memory);
                copied = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
            }
            if (!copied) GlobalFree(memory);
        }
    }
    CloseClipboard();
    return copied;
}

std::optional<GhosttyKey> mapVirtualKey(WPARAM virtualKey) {
    switch (virtualKey) {
    case VK_SPACE: return GHOSTTY_KEY_SPACE;
    case 'A': return GHOSTTY_KEY_A;
    case 'B': return GHOSTTY_KEY_B;
    case 'C': return GHOSTTY_KEY_C;
    case 'D': return GHOSTTY_KEY_D;
    case 'E': return GHOSTTY_KEY_E;
    case 'F': return GHOSTTY_KEY_F;
    case 'G': return GHOSTTY_KEY_G;
    case 'H': return GHOSTTY_KEY_H;
    case 'I': return GHOSTTY_KEY_I;
    case 'J': return GHOSTTY_KEY_J;
    case 'K': return GHOSTTY_KEY_K;
    case 'L': return GHOSTTY_KEY_L;
    case 'M': return GHOSTTY_KEY_M;
    case 'N': return GHOSTTY_KEY_N;
    case 'O': return GHOSTTY_KEY_O;
    case 'P': return GHOSTTY_KEY_P;
    case 'Q': return GHOSTTY_KEY_Q;
    case 'R': return GHOSTTY_KEY_R;
    case 'S': return GHOSTTY_KEY_S;
    case 'T': return GHOSTTY_KEY_T;
    case 'U': return GHOSTTY_KEY_U;
    case 'V': return GHOSTTY_KEY_V;
    case 'W': return GHOSTTY_KEY_W;
    case 'X': return GHOSTTY_KEY_X;
    case 'Y': return GHOSTTY_KEY_Y;
    case 'Z': return GHOSTTY_KEY_Z;
    case VK_INSERT: return GHOSTTY_KEY_INSERT;
    case VK_DELETE: return GHOSTTY_KEY_DELETE;
    case VK_HOME: return GHOSTTY_KEY_HOME;
    case VK_END: return GHOSTTY_KEY_END;
    case VK_PRIOR: return GHOSTTY_KEY_PAGE_UP;
    case VK_NEXT: return GHOSTTY_KEY_PAGE_DOWN;
    case VK_LEFT: return GHOSTTY_KEY_ARROW_LEFT;
    case VK_RIGHT: return GHOSTTY_KEY_ARROW_RIGHT;
    case VK_UP: return GHOSTTY_KEY_ARROW_UP;
    case VK_DOWN: return GHOSTTY_KEY_ARROW_DOWN;
    case VK_F1: return GHOSTTY_KEY_F1;
    case VK_F2: return GHOSTTY_KEY_F2;
    case VK_F3: return GHOSTTY_KEY_F3;
    case VK_F4: return GHOSTTY_KEY_F4;
    case VK_F5: return GHOSTTY_KEY_F5;
    case VK_F6: return GHOSTTY_KEY_F6;
    case VK_F7: return GHOSTTY_KEY_F7;
    case VK_F8: return GHOSTTY_KEY_F8;
    case VK_F9: return GHOSTTY_KEY_F9;
    case VK_F10: return GHOSTTY_KEY_F10;
    case VK_F11: return GHOSTTY_KEY_F11;
    case VK_F12: return GHOSTTY_KEY_F12;
    default: return std::nullopt;
    }
}

} // namespace

DropDownWindow::DropDownWindow(HINSTANCE instance)
    : instance_(instance), settings_(AppSettings::load()) {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.hInstance = instance_;
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.lpszClassName = windowClassName;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    windowClass.hIcon = static_cast<HICON>(LoadImageW(
        instance_,
        MAKEINTRESOURCEW(IDI_DROPCODE_ICON),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXICON),
        GetSystemMetrics(SM_CYICON),
        LR_DEFAULTCOLOR));
    windowClass.hIconSm = static_cast<HICON>(LoadImageW(
        instance_,
        MAKEINTRESOURCEW(IDI_DROPCODE_ICON),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));

    if (RegisterClassExW(&windowClass) == 0) {
        throw std::runtime_error(
            "DropCode: failed to register drop-down window class");
    }

    window_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        windowClassName,
        windowTitle,
        WS_POPUP | WS_THICKFRAME,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        900,
        480,
        nullptr,
        nullptr,
        instance_,
        this);

    if (window_ == nullptr) {
        UnregisterClassW(windowClassName, instance_);
        throw std::runtime_error(
            "DropCode: failed to create drop-down window");
    }

    if (SetLayeredWindowAttributes(
            window_,
            0,
            static_cast<BYTE>(settings_.opacityPercent() * 255 / 100),
            LWA_ALPHA) == FALSE) {
        throw std::runtime_error(
            "DropCode: failed to apply panel opacity");
    }

    // WS_THICKFRAME gives us system resizing; suppress the focus-coloured
    // DWM border line (Windows 11). No glass extension: it renders as a
    // visibly thicker rim on translucent windows.
    const DWORD borderColorNone = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(
        window_,
        DWMWA_BORDER_COLOR,
        &borderColorNone,
        sizeof(borderColorNone));

    if (RegisterHotKey(
            window_,
            toggleHotkeyId,
            settings_.toggleHotkey().modifiers | MOD_NOREPEAT,
            settings_.toggleHotkey().virtualKey) == 0) {
        DestroyWindow(window_);
        window_ = nullptr;
        UnregisterClassW(windowClassName, instance_);
        throw std::runtime_error(
            "DropCode: configured hotkey is already registered");
    }

    renderer_ = std::make_unique<DirectWriteTerminalRenderer>(window_);
    cellWidth_ = renderer_->cellWidthPixels();
    cellHeight_ = renderer_->cellHeightPixels();
    cellPitchX_ = renderer_->cellPitchWidthPixels();
    cellPitchY_ = renderer_->cellPitchHeightPixels();

    resizeTerminal();
    createSession();
    createTrayIcon();
}

void DropDownWindow::createSession() {
    terminal_.setTerminalOption(GHOSTTY_TERMINAL_OPT_USERDATA, this);
    terminal_.setTerminalOption(
        GHOSTTY_TERMINAL_OPT_WRITE_PTY,
        &DropDownWindow::ptyWriteCallback);
    terminal_.setTerminalOption(
        GHOSTTY_TERMINAL_OPT_BELL,
        &DropDownWindow::bellCallback);
    terminal_.setTerminalOption(
        GHOSTTY_TERMINAL_OPT_TITLE_CHANGED,
        &DropDownWindow::titleChangedCallback);
    terminal_.setTerminalOption(
        GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION,
        &DropDownWindow::desktopNotificationCallback);
    terminal_.setTerminalOption(
        GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE,
        &DropDownWindow::clipboardWriteCallback);

    const std::uint32_t generation = ++sessionGeneration_;
    auto newSession = std::make_unique<ConPtySession>(
        terminalColumns_,
        terminalRows_,
        settings_.childCommand(),
        [this](const std::uint8_t* bytes, std::size_t length) {
            bool scheduleOutput = false;
            {
                const std::scoped_lock lock(terminalOutputMutex_);
                pendingTerminalOutput_.insert(
                    pendingTerminalOutput_.end(), bytes, bytes + length);
                scheduleOutput = !repaintScheduled_.exchange(true);
            }
            if (scheduleOutput) {
                PostMessageW(window_, terminalOutputMessage, 0, 0);
            }
        },
        [this, generation]() {
            PostMessageW(window_, sessionExitedMessage, generation, 0);
        });
    std::unique_ptr<ConPtySession> replacedSession;
    {
        const std::scoped_lock lock(sessionMutex_);
        replacedSession = std::exchange(session_, std::move(newSession));
    }
    replacedSession.reset();
    sessionStartedTick_ = GetTickCount64();

    if (settings_.launchOnStart() && !settings_.launcherCommand().empty()) {
        std::wstring command = settings_.launcherCommand() + L"\r";
        const int utf8Length = WideCharToMultiByte(
            CP_UTF8,
            0,
            command.data(),
            static_cast<int>(command.size()),
            nullptr,
            0,
            nullptr,
            nullptr);
        if (utf8Length > 0) {
            std::vector<std::uint8_t> utf8(static_cast<std::size_t>(utf8Length));
            WideCharToMultiByte(
                CP_UTF8,
                0,
                command.data(),
                static_cast<int>(command.size()),
                reinterpret_cast<char*>(utf8.data()),
                utf8Length,
                nullptr,
                nullptr);
            writeToSession(utf8.data(), utf8.size());
        }
    }

}

void DropDownWindow::writeToSession(
    const std::uint8_t* bytes,
    std::size_t length) {
    const std::scoped_lock lock(sessionMutex_);
    if (session_ != nullptr) {
        session_->enqueueInput(bytes, length);
    }
}

void DropDownWindow::writeRawToPty(
    const std::uint8_t* bytes,
    std::size_t length) {
    writeToSession(bytes, length);
}

void DropDownWindow::onSessionExit() {
    scheduleSessionRestart();
}

void DropDownWindow::ptyWriteCallback(
    GhosttyTerminal,
    void* userdata,
    const std::uint8_t* data,
    std::size_t length) {
    static_cast<DropDownWindow*>(userdata)->writeRawToPty(data, length);
}

void DropDownWindow::bellCallback(GhosttyTerminal, void*) {
    MessageBeep(MB_OK);
}

GhosttyClipboardWriteResult DropDownWindow::clipboardWriteCallback(
    GhosttyTerminal,
    void* userdata,
    const GhosttyClipboardWrite* write) {
    if (userdata == nullptr || write == nullptr) {
        return GHOSTTY_CLIPBOARD_WRITE_RESULT_INVALID_DATA;
    }
    if (!static_cast<DropDownWindow*>(userdata)
             ->settings_.allowTerminalClipboardWrite()) {
        return GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED;
    }
    if (write->contents_len == 0) {
        if (OpenClipboard(static_cast<DropDownWindow*>(userdata)->window_) == FALSE) {
            return GHOSTTY_CLIPBOARD_WRITE_RESULT_BUSY;
        }
        const bool cleared = EmptyClipboard() != FALSE;
        CloseClipboard();
        return cleared
            ? GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS
            : GHOSTTY_CLIPBOARD_WRITE_RESULT_IO_ERROR;
    }

    for (std::size_t index = 0; index < write->contents_len; ++index) {
        const GhosttyClipboardContent& content = write->contents[index];
        const std::string_view mime(
            reinterpret_cast<const char*>(content.mime.ptr), content.mime.len);
        if (mime != "text/plain" && mime != "text/plain;charset=utf-8") continue;
        const std::string_view text(
            reinterpret_cast<const char*>(content.data.ptr), content.data.len);
        return writeUtf8Clipboard(
                   static_cast<DropDownWindow*>(userdata)->window_, text)
            ? GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS
            : GHOSTTY_CLIPBOARD_WRITE_RESULT_BUSY;
    }
    return GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED;
}

void DropDownWindow::titleChangedCallback(GhosttyTerminal, void* userdata) {
    PostMessageW(
        static_cast<DropDownWindow*>(userdata)->window_,
        titleChangedMessage,
        0,
        0);
}

void DropDownWindow::desktopNotificationCallback(
    GhosttyTerminal,
    void* userdata,
    const GhosttyTerminalDesktopNotification* notification) {
    if (userdata == nullptr || notification == nullptr) return;
    auto convert = [](const GhosttyString& s) {
        if (s.len == 0 || s.ptr == nullptr) return std::wstring();
        int wideLength = MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            reinterpret_cast<const char*>(s.ptr),
            static_cast<int>(s.len),
            nullptr,
            0);
        if (wideLength <= 0) return std::wstring();
        std::wstring wide(static_cast<std::size_t>(wideLength), L'\0');
        MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            reinterpret_cast<const char*>(s.ptr),
            static_cast<int>(s.len),
            wide.data(),
            wideLength);
        return wide;
    };
    auto* payload = new std::pair<std::wstring, std::wstring>(
        convert(notification->title),
        convert(notification->body));
    if (PostMessageW(
        static_cast<DropDownWindow*>(userdata)->window_,
        notificationMessage,
        0,
        reinterpret_cast<LPARAM>(payload)) == FALSE) {
        delete payload;
    }
}

void DropDownWindow::createTrayIcon() {
    trayIcon_.cbSize = sizeof(trayIcon_);
    trayIcon_.hWnd = window_;
    trayIcon_.uID = 1;
    trayIcon_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_GUID | NIF_SHOWTIP;
    trayIcon_.uCallbackMessage = trayCallbackMessage;
    trayIcon_.guidItem = trayIconGuid;
    trayIcon_.hIcon = static_cast<HICON>(LoadImageW(
        instance_,
        MAKEINTRESOURCEW(IDI_DROPCODE_ICON),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));
    if (trayIcon_.hIcon == nullptr) {
        trayIcon_.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    }
    wcscpy_s(trayIcon_.szTip, L"DropCode");
    taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
    addTrayIcon();
}

void DropDownWindow::addTrayIcon() {
    if (Shell_NotifyIconW(NIM_ADD, &trayIcon_) == FALSE) {
        throw std::runtime_error(
            "DropCode: failed to create tray icon");
    }
    trayIcon_.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &trayIcon_);
}

void DropDownWindow::removeTrayIcon() noexcept {
    if (trayIcon_.hWnd != nullptr) {
        Shell_NotifyIconW(NIM_DELETE, &trayIcon_);
        trayIcon_.hWnd = nullptr;
    }
}

void DropDownWindow::showTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) return;
    const BOOL visible = IsWindowVisible(window_);
    AppendMenuW(
        menu,
        MF_STRING,
        trayMenuShowHide,
        visible != FALSE ? L"Hide" : L"Show");
    AppendMenuW(menu, MF_STRING, trayMenuRestartShell, L"Restart Shell");

    AppendMenuW(
        menu,
        MF_STRING,
        trayMenuLauncherCommand,
        L"Launcher Command...");
    AppendMenuW(menu, MF_STRING, trayMenuToggleHotkey, L"Hotkey...");

    HMENU opacityMenu = CreatePopupMenu();
    if (opacityMenu != nullptr) {
        for (UINT index = 0;
             index < ARRAYSIZE(opacityChoicesPercent);
             ++index) {
            wchar_t label[16]{};
            swprintf_s(label, L"%u%%", opacityChoicesPercent[index]);
            AppendMenuW(
                opacityMenu,
                MF_STRING |
                    (settings_.opacityPercent() == opacityChoicesPercent[index]
                         ? MF_CHECKED
                         : MF_UNCHECKED),
                trayMenuOpacityBase + static_cast<int>(index),
                label);
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(opacityMenu), L"Opacity");
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, trayMenuQuit, L"Quit");

    POINT cursor{};
    GetCursorPos(&cursor);
    if (IsWindowVisible(window_) == FALSE) {
        const HWND foregroundWindow = GetForegroundWindow();
        if (foregroundWindow != window_) {
            previousForegroundWindow_ = foregroundWindow;
        }
    }
    SetForegroundWindow(window_);
    const int command = TrackPopupMenu(
        menu,
        TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        cursor.x,
        cursor.y,
        0,
        window_,
        nullptr);
    DestroyMenu(menu);

    switch (command) {
    case trayMenuShowHide:
        toggleVisibility();
        break;
    case trayMenuRestartShell:
        restartShell();
        break;
    case trayMenuLauncherCommand:
        configureLauncherCommand();
        break;
    case trayMenuToggleHotkey:
        configureToggleHotkey();
        break;
    case trayMenuQuit:
        quitApplication();
        break;
    default:
        if (command >= trayMenuOpacityBase &&
            command < trayMenuOpacityBase +
                static_cast<int>(ARRAYSIZE(opacityChoicesPercent))) {
            applyOpacity(
                opacityChoicesPercent[command - trayMenuOpacityBase]);
        }
        break;
    }
}

void DropDownWindow::configureLauncherCommand() {
    TextSettingDialog setting{
        L"Launcher Command",
        L"Command to run after the shell starts:",
        settings_.launcherCommand(),
        false};
    if (DialogBoxParamW(
            instance_,
            MAKEINTRESOURCEW(IDD_TEXT_SETTING),
            window_,
            textSettingDialogProcedure,
            reinterpret_cast<LPARAM>(&setting)) != IDOK) {
        return;
    }
    settings_.setLauncherCommand(std::move(setting.value));
    restartShell();
}

void DropDownWindow::configureToggleHotkey() {
    TextSettingDialog setting{
        L"Global Hotkey",
        L"Press the shortcut, then select OK:",
        settings_.toggleHotkeyText(),
        true};
    const GlobalHotkey previousHotkey = settings_.toggleHotkey();
    UnregisterHotKey(window_, toggleHotkeyId);
    if (DialogBoxParamW(
            instance_,
            MAKEINTRESOURCEW(IDD_TEXT_SETTING),
            window_,
            textSettingDialogProcedure,
            reinterpret_cast<LPARAM>(&setting)) != IDOK) {
        RegisterHotKey(
            window_,
            toggleHotkeyId,
            previousHotkey.modifiers | MOD_NOREPEAT,
            previousHotkey.virtualKey);
        return;
    }

    const auto hotkey = GlobalHotkey::parse(setting.value);
    if (!hotkey.has_value()) {
        MessageBoxW(
            window_,
            L"Enter a modifier and one supported key, such as Ctrl+Space, "
            L"Ctrl+Shift+F12, or Win+Backtick.",
            windowTitle,
            MB_OK | MB_ICONWARNING);
        RegisterHotKey(
            window_,
            toggleHotkeyId,
            previousHotkey.modifiers | MOD_NOREPEAT,
            previousHotkey.virtualKey);
        return;
    }

    if (RegisterHotKey(
            window_,
            toggleHotkeyId,
            hotkey->modifiers | MOD_NOREPEAT,
            hotkey->virtualKey) == 0) {
        RegisterHotKey(
            window_,
            toggleHotkeyId,
            previousHotkey.modifiers | MOD_NOREPEAT,
            previousHotkey.virtualKey);
        MessageBoxW(
            window_,
            L"That shortcut is unavailable. The previous hotkey is still active.",
            windowTitle,
            MB_OK | MB_ICONWARNING);
        return;
    }
    settings_.setToggleHotkey(std::move(setting.value));
}

void DropDownWindow::restartShell() {
    KillTimer(window_, sessionRestartTimerId);
    automaticRestartCount_ = 0;
    stopSession();
    terminal_.reset();
    terminal_.resize(
        terminalColumns_, terminalRows_,
        static_cast<std::uint32_t>(cellPitchX_ + 0.5F),
        static_cast<std::uint32_t>(cellPitchY_ + 0.5F));
    lastFrame_.reset();
    selecting_ = false;
    reportingLeftMouse_ = false;
    reportingRightMouse_ = false;
    pendingHighSurrogate_ = 0;
    suppressNextChar_ = false;
    SetWindowTextW(window_, windowTitle);
    createSession();
    InvalidateRect(window_, nullptr, FALSE);
}

void DropDownWindow::stopSession() noexcept {
    std::unique_ptr<ConPtySession> oldSession;
    {
        const std::scoped_lock lock(sessionMutex_);
        oldSession = std::move(session_);
    }
    oldSession.reset();
    {
        const std::scoped_lock lock(terminalOutputMutex_);
        pendingTerminalOutput_.clear();
        repaintScheduled_ = false;
    }
}

void DropDownWindow::scheduleSessionRestart() {
    stopSession();
    constexpr ULONGLONG stableSessionMilliseconds = 30'000;
    if (GetTickCount64() - sessionStartedTick_ >= stableSessionMilliseconds) {
        automaticRestartCount_ = 0;
    }
    if (automaticRestartCount_ >= maximumAutomaticRestarts) {
        diagnosticsLog("session restart limit reached");
        return;
    }
    const UINT delay = initialSessionRestartDelayMs << automaticRestartCount_;
    ++automaticRestartCount_;
    if (SetTimer(window_, sessionRestartTimerId, delay, nullptr) == 0) {
        diagnosticsLog("failed to schedule session restart");
    }
}

void DropDownWindow::quitApplication() {
    removeTrayIcon();
    DestroyWindow(window_);
}

DropDownWindow::~DropDownWindow() {
    KillTimer(window_, slideAnimationTimerId);
    KillTimer(window_, hotkeyReleaseTimerId);
    removeTrayIcon();
    KillTimer(window_, sessionRestartTimerId);
    stopSession();
    renderer_.reset();
    if (window_ != nullptr) {
        UnregisterHotKey(window_, toggleHotkeyId);
        DestroyWindow(window_);
    }
    UnregisterClassW(windowClassName, instance_);
}

int DropDownWindow::run() {
    showOnActiveMonitor();

    MSG message{};
    for (;;) {
        const int result = GetMessageW(&message, nullptr, 0, 0);
        if (result == 0) {
            diagnosticsLog("GetMessage: WM_QUIT received");
            break;
        }
        if (result == -1) {
            diagnosticsLog("GetMessage: error -1, exiting loop");
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

LRESULT CALLBACK DropDownWindow::windowProcedure(
    HWND window,
    UINT message,
    WPARAM wParam,
    LPARAM lParam) {
    DropDownWindow* self = nullptr;
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<DropDownWindow*>(create->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(
            window,
            GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DropDownWindow*>(
            GetWindowLongPtrW(window, GWLP_USERDATA));
    }

    return self == nullptr
        ? DefWindowProcW(window, message, wParam, lParam)
        : self->handleMessage(message, wParam, lParam);
}

LRESULT DropDownWindow::handleMessage(
    UINT message,
    WPARAM wParam,
    LPARAM lParam) {
    // Exceptions must never escape a window procedure; Win32 would terminate
    // the process. Failures degrade to skipping the message handling.
    try {
        return handleMessageInner(message, wParam, lParam);
    } catch (const std::exception& error) {
        diagnosticsLog(
            std::string("exception in message ") +
            std::to_string(message) + ": " + error.what());
        return DefWindowProcW(window_, message, wParam, lParam);
    } catch (...) {
        diagnosticsLog(
            std::string("non-std exception in message ") +
            std::to_string(message));
        return DefWindowProcW(window_, message, wParam, lParam);
    }
}

LRESULT DropDownWindow::handleMessageInner(
    UINT message,
    WPARAM wParam,
    LPARAM lParam) {
    if (message == taskbarCreatedMessage_) {
        addTrayIcon();
        return 0;
    }

    switch (message) {
    case WM_NCACTIVATE:
        // The thick frame exists only for resize behavior. Letting the default
        // procedure repaint it on deactivation reveals the inactive grey rim.
        return TRUE;
    case WM_NCCALCSIZE:
        if (wParam != FALSE) {
            // Keep the client area equal to the window rect so the
            // thick-frame style used for resizing stays invisible.
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        const UINT zone = hitTestResizeBorder(lParam);
        if (zone != HTCLIENT) {
            return zone;
        }
        break;
    }
    case WM_ENTERSIZEMOVE:
        beginCenteredResize();
        break;
    case WM_SIZING:
        applyCenteredResize(wParam, lParam);
        return TRUE;
    case WM_EXITSIZEMOVE:
        savePanelSize();
        break;
    case WM_HOTKEY:
        if (wParam == toggleHotkeyId) {
            beginHotkeyGesture();
            return 0;
        }
        break;
    case WM_KEYDOWN:
        suppressNextChar_ = false;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            if (wParam == 'C') {
                if (copySelectionToClipboard()) {
                    // Plain Ctrl+C is also interrupt on Windows. Clear the
                    // copied selection so the next press reaches the program.
                    terminal_.clearSelection();
                    InvalidateRect(window_, nullptr, FALSE);
                    return 0;
                }
            }
            if (wParam == 'V') {
                pasteClipboard();
                return 0;
            }
            if (wParam == 'A' && (GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                terminal_.selectAll();
                InvalidateRect(window_, nullptr, FALSE);
                return 0;
            }
        }
        // Escape is delivered to the running program (vim, herdr, etc.);
        // the panel is hidden only via Ctrl+` or the tray menu.
        if (writeSpecialKey(wParam, lParam)) return 0;
        // Modifier combos must never fall through to WM_CHAR: Ctrl+C would
        // be delivered twice (encoder + raw 0x03 char) corrupting input.
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 ||
            (GetKeyState(VK_MENU) & 0x8000) != 0) {
            return 0;
        }
        break;
    case WM_CHAR:
        if (suppressNextChar_) {
            suppressNextChar_ = false;
            return 0;
        }
        writeCharacter(static_cast<wchar_t>(wParam));
        return 0;
    case WM_LBUTTONDOWN: {
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
            openHyperlinkAtPosition(
                GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) {
            return 0;
        }
        if (forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_PRESS,
                true,
                GHOSTTY_MOUSE_BUTTON_LEFT,
                GET_X_LPARAM(lParam),
                GET_Y_LPARAM(lParam))) {
            reportingLeftMouse_ = true;
            SetCapture(window_);
            return 0;
        }
        SetCapture(window_);
        selecting_ = true;
        RECT clientArea{};
        GetClientRect(window_, &clientArea);
        const int downX = (std::clamp)(GET_X_LPARAM(lParam), 0, static_cast<int>(clientArea.right) - 1);
        const int downY = (std::clamp)(GET_Y_LPARAM(lParam), 0, static_cast<int>(clientArea.bottom) - 1);
        selectionDownColumn_ = static_cast<std::uint16_t>(static_cast<int>(downX / cellPitchX_));
        selectionDownRow_ = static_cast<std::uint16_t>(static_cast<int>(downY / cellPitchY_));
        updateMouseSelection(lParam, true);
        return 0;
    }
    case WM_MOUSEMOVE:
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
            !hyperlinkAtPosition(
                GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)).empty()) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
        } else {
            SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
        }
        if (reportingLeftMouse_) {
            (void)forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_MOTION,
                true,
                GHOSTTY_MOUSE_BUTTON_LEFT,
                GET_X_LPARAM(lParam),
                GET_Y_LPARAM(lParam));
            return 0;
        }
        if (!selecting_ && terminal_.mouseTrackingActive()) {
            // Hover motion for any-event trackers (hover highlighting).
            (void)forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_MOTION,
                false,
                GHOSTTY_MOUSE_BUTTON_UNKNOWN,
                GET_X_LPARAM(lParam),
                GET_Y_LPARAM(lParam));
            return 0;
        }
        if (selecting_ && (wParam & MK_LBUTTON) != 0) {
            updateMouseSelection(lParam, false);
        }
        return 0;
    case WM_LBUTTONUP:
        if (reportingLeftMouse_) {
            reportingLeftMouse_ = false;
            (void)forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_RELEASE,
                true,
                GHOSTTY_MOUSE_BUTTON_LEFT,
                GET_X_LPARAM(lParam),
                GET_Y_LPARAM(lParam));
            ReleaseCapture();
            return 0;
        }
        if (selecting_) {
            selecting_ = false;
            ReleaseCapture();
            const int x = (std::max)(0, GET_X_LPARAM(lParam));
            const int y = (std::max)(0, GET_Y_LPARAM(lParam));
            const auto upColumn =
                static_cast<std::uint16_t>(static_cast<int>(x / cellPitchX_));
            const auto upRow =
                static_cast<std::uint16_t>(static_cast<int>(y / cellPitchY_));
            if (upColumn == selectionDownColumn_ && upRow == selectionDownRow_) {
                // A plain click (no drag) must not leave a one-cell
                // selection behind: it would make the next Ctrl+C act as
                // Copy instead of reaching the program.
                terminal_.clearSelection();
            } else {
                terminal_.endSelection(upColumn, upRow);
            }
            InvalidateRect(window_, nullptr, FALSE);
        }
        return 0;
    case WM_RBUTTONDOWN:
        if (copySelectionToClipboard()) return 0;
        if (forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_PRESS,
                true,
                GHOSTTY_MOUSE_BUTTON_RIGHT,
                GET_X_LPARAM(lParam),
                GET_Y_LPARAM(lParam))) {
            reportingRightMouse_ = true;
            SetCapture(window_);
        }
        return 0;
    case WM_RBUTTONUP:
        if (reportingRightMouse_) {
            reportingRightMouse_ = false;
            (void)forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_RELEASE,
                true,
                GHOSTTY_MOUSE_BUTTON_RIGHT,
                GET_X_LPARAM(lParam),
                GET_Y_LPARAM(lParam));
            ReleaseCapture();
        }
        return 0;
    case WM_MOUSEWHEEL: {
        const POINT wheelCursor{
            GET_X_LPARAM(lParam),
            GET_Y_LPARAM(lParam)};
        POINT local = wheelCursor;
        ScreenToClient(window_, &local);
        const GhosttyMouseButton wheelButton =
            GET_WHEEL_DELTA_WPARAM(wParam) > 0
                ? GHOSTTY_MOUSE_BUTTON_FOUR
                : GHOSTTY_MOUSE_BUTTON_FIVE;
        if (forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_PRESS,
                true,
                wheelButton,
                local.x,
                local.y)) {
            return 0;
        }
        const int wheelDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        terminal_.scrollViewport(-wheelDelta / WHEEL_DELTA * 3);
        InvalidateRect(window_, nullptr, FALSE);
        return 0;
    }
    case WM_SIZE:
        if (renderer_ != nullptr) {
            renderer_->resize();
            cellWidth_ = renderer_->cellWidthPixels();
            cellHeight_ = renderer_->cellHeightPixels();
            cellPitchX_ = renderer_->cellPitchWidthPixels();
            cellPitchY_ = renderer_->cellPitchHeightPixels();
        }
        resizeTerminal();
        return 0;
    case WM_DPICHANGED: {
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(
            window_, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left,
            suggested->bottom - suggested->top,
            SWP_NOACTIVATE | SWP_NOZORDER);
        renderer_ = std::make_unique<DirectWriteTerminalRenderer>(window_);
        cellWidth_ = renderer_->cellWidthPixels();
        cellHeight_ = renderer_->cellHeightPixels();
        cellPitchX_ = renderer_->cellPitchWidthPixels();
        cellPitchY_ = renderer_->cellPitchHeightPixels();
        resizeTerminal();
        lastFrame_.reset();
        InvalidateRect(window_, nullptr, FALSE);
        return 0;
    }
    case WM_PAINT:
        paintTerminal();
        return 0;
    case terminalOutputMessage:
        {
            std::vector<std::uint8_t> output;
            {
                const std::scoped_lock lock(terminalOutputMutex_);
                output.swap(pendingTerminalOutput_);
                repaintScheduled_ = false;
            }
            if (!output.empty()) terminal_.write(output.data(), output.size());
        }
        InvalidateRect(window_, nullptr, FALSE);
        return 0;
    case titleChangedMessage: {
        const std::string title = terminal_.currentTitle();
        if (!title.empty()) {
            const int wideLength = MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS,
                title.data(), static_cast<int>(title.size()),
                nullptr, 0);
            if (wideLength > 0) {
                std::wstring wide(static_cast<std::size_t>(wideLength), L'\0');
                MultiByteToWideChar(
                    CP_UTF8, MB_ERR_INVALID_CHARS,
                    title.data(), static_cast<int>(title.size()),
                    wide.data(), wideLength);
                SetWindowTextW(window_, wide.c_str());
            }
        }
        return 0;
    }
    case notificationMessage: {
        const auto* payload =
            reinterpret_cast<std::pair<std::wstring, std::wstring>*>(lParam);
        if (payload != nullptr && trayIcon_.hWnd != nullptr) {
            wcsncpy_s(trayIcon_.szInfoTitle, payload->first.c_str(), _TRUNCATE);
            wcsncpy_s(trayIcon_.szInfo, payload->second.c_str(), _TRUNCATE);
            trayIcon_.uFlags |= NIF_INFO;
            trayIcon_.dwInfoFlags = NIIF_INFO;
            Shell_NotifyIconW(NIM_MODIFY, &trayIcon_);
            trayIcon_.uFlags &= ~NIF_INFO;
        }
        delete payload;
        return 0;
    }
    case sessionExitedMessage:
        if (wParam == sessionGeneration_ && session_ != nullptr) {
            onSessionExit();
        }
        return 0;
    case trayCallbackMessage:
        if (LOWORD(lParam) == WM_LBUTTONUP) {
            toggleVisibility();
        } else if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU) {
            showTrayMenu();
        }
        return 0;
    case WM_TIMER:
        if (wParam == hotkeyReleaseTimerId) {
            if (!isToggleHotkeyPressed()) finishHotkeyGesture();
            return 0;
        }
        if (wParam == slideAnimationTimerId) {
            stepSlideAnimation();
            return 0;
        }
        if (wParam == sessionRestartTimerId) {
            KillTimer(window_, sessionRestartTimerId);
            terminal_.reset();
            terminal_.resize(
                terminalColumns_, terminalRows_,
                static_cast<std::uint32_t>(cellPitchX_ + 0.5F),
                static_cast<std::uint32_t>(cellPitchY_ + 0.5F));
            lastFrame_.reset();
            createSession();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE: {
        if (reportingLeftMouse_ || reportingRightMouse_) {
            POINT cursor{};
            GetCursorPos(&cursor);
            ScreenToClient(window_, &cursor);
            (void)forwardMouseEvent(
                GHOSTTY_MOUSE_ACTION_RELEASE,
                true,
                reportingLeftMouse_
                    ? GHOSTTY_MOUSE_BUTTON_LEFT
                    : GHOSTTY_MOUSE_BUTTON_RIGHT,
                cursor.x,
                cursor.y);
        }
        selecting_ = false;
        reportingLeftMouse_ = false;
        reportingRightMouse_ = false;
        if (GetCapture() == window_) ReleaseCapture();
        return 0;
    }
    case WM_CLOSE:
        hideAndRestoreFocus();
        return 0;
    case WM_DESTROY: {
        diagnosticsLog("WM_DESTROY received");
        stopSession();
        MSG pending{};
        while (PeekMessageW(
                   &pending, window_, notificationMessage, notificationMessage,
                   PM_REMOVE) != FALSE) {
            delete reinterpret_cast<std::pair<std::wstring, std::wstring>*>(
                pending.lParam);
        }
        window_ = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    default:
        break;
    }

    return DefWindowProcW(window_, message, wParam, lParam);
}

UINT DropDownWindow::hitTestResizeBorder(LPARAM lParam) {
    const POINT cursor{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    RECT windowRect{};
    if (GetWindowRect(window_, &windowRect) == FALSE) {
        return HTCLIENT;
    }

    const bool overLeft = cursor.x < windowRect.left + resizeBorderPx;
    const bool overRight = cursor.x >= windowRect.right - resizeBorderPx;
    const bool overBottom = cursor.y >= windowRect.bottom - resizeBorderPx;

    // While a TUI owns the mouse, keep only the two bottom corner handles
    // alive so resizing stays possible; everything else belongs to it.
    if (terminal_.mouseTrackingActive()) {
        if (overLeft && overBottom) return HTBOTTOMLEFT;
        if (overRight && overBottom) return HTBOTTOMRIGHT;
        return HTCLIENT;
    }

    // The top edge is never a resize zone: the panel is top-pinned and
    // TUIs place clickable controls on the very first row.
    if (overLeft && overBottom) return HTBOTTOMLEFT;
    if (overRight && overBottom) return HTBOTTOMRIGHT;
    if (overLeft) return HTLEFT;
    if (overRight) return HTRIGHT;
    if (overBottom) return HTBOTTOM;
    return HTCLIENT;
}

void DropDownWindow::beginCenteredResize() {
    if (GetWindowRect(window_, &resizeStartRect_) != FALSE) {
        resizeCenter_.x = (resizeStartRect_.left + resizeStartRect_.right) / 2;
        resizeCenter_.y = (resizeStartRect_.top + resizeStartRect_.bottom) / 2;
    }
}

void DropDownWindow::applyCenteredResize(
    WPARAM sizingEdge,
    LPARAM proposedRect) {
    auto& rect = *reinterpret_cast<RECT*>(proposedRect);
    const LONG centerX = resizeCenter_.x;
    const POINT cursor{
        GET_X_LPARAM(GetMessagePos()),
        GET_Y_LPARAM(GetMessagePos())};

    // Mirror horizontal drags around the pre-drag centre so the panel
    // stays centred, but pin the top edge: vertical drags only move the
    // bottom edge, matching the drop-down-from-top behaviour.
    const bool dragLeft = sizingEdge == WMSZ_LEFT ||
        sizingEdge == WMSZ_TOPLEFT || sizingEdge == WMSZ_BOTTOMLEFT;
    const bool dragRight = sizingEdge == WMSZ_RIGHT ||
        sizingEdge == WMSZ_TOPRIGHT || sizingEdge == WMSZ_BOTTOMRIGHT;
    const bool dragBottom = sizingEdge == WMSZ_BOTTOM ||
        sizingEdge == WMSZ_BOTTOMLEFT || sizingEdge == WMSZ_BOTTOMRIGHT;

    if (dragLeft) {
        rect.left = (std::min)(static_cast<LONG>(cursor.x), centerX - minimumPanelWidth / 2);
        rect.right = 2 * centerX - rect.left;
    } else if (dragRight) {
        rect.right = (std::max)(static_cast<LONG>(cursor.x), centerX + minimumPanelWidth / 2);
        rect.left = 2 * centerX - rect.right;
    }

    if (dragBottom) {
        rect.top = resizeStartRect_.top;
        rect.bottom = (std::max)(
            static_cast<LONG>(cursor.y),
            rect.top + minimumPanelHeight);
    } else {
        // Top edge and top corners never resize vertically.
        rect.top = resizeStartRect_.top;
        rect.bottom = resizeStartRect_.bottom;
    }
}

void DropDownWindow::applyOpacity(std::uint32_t opacityPercent) {
    settings_.setOpacityPercent(opacityPercent);
    SetLayeredWindowAttributes(
        window_,
        0,
        static_cast<BYTE>(settings_.opacityPercent() * 255 / 100),
        LWA_ALPHA);
}

void DropDownWindow::savePanelSize() {
    RECT windowRect{};
    if (GetWindowRect(window_, &windowRect) == FALSE) return;
    const HMONITOR monitor = MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (GetMonitorInfoW(monitor, &monitorInfo) == FALSE) return;
    const LONG workWidth = monitorInfo.rcWork.right - monitorInfo.rcWork.left;
    const LONG workHeight = monitorInfo.rcWork.bottom - monitorInfo.rcWork.top;
    if (workWidth <= 0 || workHeight <= 0) return;

    const auto panelWidthPercent = static_cast<std::uint32_t>(
        std::clamp<LONG>(
            (windowRect.right - windowRect.left) * 100 / workWidth,
            20,
            100));
    const auto panelHeightPercent = static_cast<std::uint32_t>(
        std::clamp<LONG>(
            (windowRect.bottom - windowRect.top) * 100 / workHeight,
            10,
            90));
    settings_.setPanelSizePercent(panelWidthPercent, panelHeightPercent);
}

void DropDownWindow::toggleVisibility() {
    if (IsWindowVisible(window_) != FALSE) {
        hideAndRestoreFocus();
    } else {
        showOnActiveMonitor();
    }
}

void DropDownWindow::beginHotkeyGesture() {
    if (hotkeyGestureActive_) return;

    hotkeyGestureActive_ = true;
    hotkeyGestureStartedVisible_ = IsWindowVisible(window_) != FALSE;
    hotkeyPressedTick_ = GetTickCount64();
    if (!hotkeyGestureStartedVisible_) showOnActiveMonitor();

    if (SetTimer(
            window_,
            hotkeyReleaseTimerId,
            hotkeyReleasePollIntervalMs,
            nullptr) == 0) {
        hotkeyGestureActive_ = false;
        if (hotkeyGestureStartedVisible_) hideAndRestoreFocus();
    }
}

void DropDownWindow::finishHotkeyGesture() {
    KillTimer(window_, hotkeyReleaseTimerId);
    if (!hotkeyGestureActive_) return;

    const bool held = GetTickCount64() - hotkeyPressedTick_ >=
        hotkeyHoldThresholdMs;
    hotkeyGestureActive_ = false;
    if (held || hotkeyGestureStartedVisible_) hideAndRestoreFocus();
}

bool DropDownWindow::isToggleHotkeyPressed() const {
    const GlobalHotkey& hotkey = settings_.toggleHotkey();
    if ((GetAsyncKeyState(static_cast<int>(hotkey.virtualKey)) & 0x8000) == 0) {
        return false;
    }
    if ((hotkey.modifiers & MOD_CONTROL) != 0 &&
        (GetAsyncKeyState(VK_CONTROL) & 0x8000) == 0) {
        return false;
    }
    if ((hotkey.modifiers & MOD_ALT) != 0 &&
        (GetAsyncKeyState(VK_MENU) & 0x8000) == 0) {
        return false;
    }
    if ((hotkey.modifiers & MOD_SHIFT) != 0 &&
        (GetAsyncKeyState(VK_SHIFT) & 0x8000) == 0) {
        return false;
    }
    if ((hotkey.modifiers & MOD_WIN) != 0 &&
        (GetAsyncKeyState(VK_LWIN) & 0x8000) == 0 &&
        (GetAsyncKeyState(VK_RWIN) & 0x8000) == 0) {
        return false;
    }
    return true;
}

void DropDownWindow::showOnActiveMonitor() {
    const HWND foregroundWindow = GetForegroundWindow();
    if (foregroundWindow != window_) {
        previousForegroundWindow_ = foregroundWindow;
    }

    const HMONITOR monitor = MonitorFromWindow(
        previousForegroundWindow_ != nullptr ? previousForegroundWindow_ : window_,
        MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (GetMonitorInfoW(monitor, &monitorInfo) == FALSE) {
        monitorInfo.rcWork = {
            0,
            0,
            GetSystemMetrics(SM_CXSCREEN),
            GetSystemMetrics(SM_CYSCREEN)};
    }

    const RECT workArea = monitorInfo.rcWork;
    const int workWidth = workArea.right - workArea.left;
    const int width = workWidth * static_cast<int>(settings_.panelWidthPercent()) / 100;
    const int height = (workArea.bottom - workArea.top) *
        static_cast<int>(settings_.panelHeightPercent()) / 100;
    // Drop from the top of the monitor, horizontally centred.
    const int left = workArea.left + (workWidth - width) / 2;

    slideTargetRect_ = RECT{left, workArea.top, left + width, workArea.top + height};
    slideDirection_ = down;
    forceRepaintOnShow_ = true;
    InvalidateRect(window_, nullptr, FALSE);
    SetWindowPos(
        window_,
        HWND_TOPMOST,
        left,
        workArea.top - height,
        width,
        height,
        SWP_SHOWWINDOW | SWP_NOACTIVATE);
    SetTimer(window_, slideAnimationTimerId, slideAnimationIntervalMs, nullptr);
}

void DropDownWindow::hideAndRestoreFocus() {
    KillTimer(window_, slideAnimationTimerId);
    RECT visibleRect{};
    if (GetWindowRect(window_, &visibleRect) != FALSE) {
        slideTargetRect_ = visibleRect;
    }
    slideDirection_ = up;
    SetTimer(window_, slideAnimationTimerId, slideAnimationIntervalMs, nullptr);
}

void DropDownWindow::stepSlideAnimation() {
    RECT current{};
    if (GetWindowRect(window_, &current) == FALSE) {
        KillTimer(window_, slideAnimationTimerId);
        slideDirection_ = none;
        return;
    }

    const int height = current.bottom - current.top;
    const int step = (std::max)(height / 12, 12);
    int top = current.top;

    if (slideDirection_ == down) {
        top = (std::min)(static_cast<int>(top) + step, static_cast<int>(slideTargetRect_.top));
        if (top >= slideTargetRect_.top) {
            KillTimer(window_, slideAnimationTimerId);
            slideDirection_ = none;
            SetWindowPos(
                window_,
                HWND_TOPMOST,
                current.left,
                top,
                0,
                0,
                SWP_NOSIZE);
            SetForegroundWindow(window_);
            SetFocus(window_);
            return;
        }
    } else if (slideDirection_ == up) {
        top -= step;
        if (top <= slideTargetRect_.top - height) {
            KillTimer(window_, slideAnimationTimerId);
            slideDirection_ = none;
            const HWND windowToRestore = selectWindowToRestoreAfterHide(
                window_,
                GetForegroundWindow(),
                previousForegroundWindow_);
            ShowWindow(window_, SW_HIDE);
            if (windowToRestore != nullptr &&
                IsWindow(windowToRestore) != FALSE) {
                SetForegroundWindow(windowToRestore);
            }
            return;
        }
    } else {
        KillTimer(window_, slideAnimationTimerId);
        return;
    }

    SetWindowPos(window_, nullptr, current.left, top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
}

void DropDownWindow::paintTerminal() {
    PAINTSTRUCT paint{};
    BeginPaint(window_, &paint);
    struct PaintGuard {
        HWND window;
        PAINTSTRUCT* paint;
        ~PaintGuard() { EndPaint(window, paint); }
    } paintGuard{window_, &paint};
    const TerminalRenderFrame frame = terminal_.createRenderFrame();
    bool renderTargetLost = false;
    if (!frame.clean) {
        lastFrame_ = frame;
        renderTargetLost = renderer_->draw(frame);
    } else if (forceRepaintOnShow_ && lastFrame_.has_value()) {
        // After hide/show the D2D surface is blank; repaint the last known
        // frame even though Ghostty reports nothing dirty.
        renderTargetLost = renderer_->draw(*lastFrame_);
    }
    forceRepaintOnShow_ = renderTargetLost;
    if (renderTargetLost) InvalidateRect(window_, nullptr, FALSE);
}

void DropDownWindow::resizeTerminal() {
    if (window_ == nullptr || cellPitchX_ <= 0.0F || cellPitchY_ <= 0.0F) {
        return;
    }
    RECT clientArea{};
    GetClientRect(window_, &clientArea);
    const int clientWidth = static_cast<int>(clientArea.right - clientArea.left);
    const int clientHeight = static_cast<int>(clientArea.bottom - clientArea.top);
    // Fractional pitch: maximises columns so TUIs fill the full width.
    const auto columns = static_cast<std::uint16_t>((std::clamp)(
        static_cast<int>(clientWidth / cellPitchX_), 1, SHRT_MAX));
    const auto rows = static_cast<std::uint16_t>((std::clamp)(
        static_cast<int>(clientHeight / cellPitchY_), 1, SHRT_MAX));
    terminalColumns_ = columns;
    terminalRows_ = rows;
    terminal_.resize(
        columns,
        rows,
        static_cast<std::uint32_t>(cellPitchX_ + 0.5F),
        static_cast<std::uint32_t>(cellPitchY_ + 0.5F));
    const std::scoped_lock lock(sessionMutex_);
    if (session_ != nullptr) {
        session_->resize(columns, rows);
    }
}

void DropDownWindow::writeCharacter(wchar_t character) {
    if (character == L'\r') {
        const std::uint8_t carriageReturn = '\r';
        writeToSession(&carriageReturn, 1);
        return;
    }
    if (character == L'\b') {
        const std::uint8_t backspace = 0x7f;
        writeToSession(&backspace, 1);
        return;
    }
    // Reassemble surrogate pairs split across WM_CHAR messages so CJK/emoji
    // input converts to valid UTF-8.
    if (character >= 0xD800 && character <= 0xDBFF) {
        pendingHighSurrogate_ = character;
        return;
    }
    wchar_t sequence[2]{character, L'\0'};
    int sequenceLength = 1;
    if (character >= 0xDC00 && character <= 0xDFFF) {
        if (pendingHighSurrogate_ == 0) {
            return; // stray low surrogate: drop
        }
        sequence[0] = pendingHighSurrogate_;
        pendingHighSurrogate_ = 0;
        sequenceLength = 2;
    } else {
        pendingHighSurrogate_ = 0;
    }

    std::array<char, 8> utf8{};
    const int length = WideCharToMultiByte(
        CP_UTF8,
        0,
        sequence,
        sequenceLength,
        utf8.data(),
        static_cast<int>(utf8.size()),
        nullptr,
        nullptr);
    if (length > 0) {
        writeToSession(
            reinterpret_cast<const std::uint8_t*>(utf8.data()),
            static_cast<std::size_t>(length));
    }
}

bool DropDownWindow::writeSpecialKey(WPARAM virtualKey, LPARAM keyData) {
    if (session_ == nullptr) {
        return false;
    }
    const auto key = mapVirtualKey(virtualKey);
    if (!key.has_value()) {
        return false;
    }

    const GhosttyMods mods = currentModifiers();
    const bool hasCtrlAltSuper =
        (mods & (GHOSTTY_MODS_CTRL | GHOSTTY_MODS_ALT | GHOSTTY_MODS_SUPER)) != 0;
    const bool textLike =
        (virtualKey >= '0' && virtualKey <= 'Z') || virtualKey == VK_SPACE ||
        (virtualKey >= VK_OEM_1 && virtualKey <= VK_OEM_7);
    // Plain text keys belong to WM_CHAR: TranslateMessage applies the full
    // layout (shift, dead keys, IME). The encoder takes over only for
    // modified keys, or when the app asked Kitty protocol to report all.
    if (textLike && !hasCtrlAltSuper && !terminal_.kittyReportAllKeys()) {
        return false;
    }

    const bool repeated = (keyData & (1LL << 30)) != 0;

    // Derive the key's text from the active layout with Ctrl stripped:
    // Ghostty's encoder needs it for Kitty-protocol associated-text mode,
    // without which TUIs (herdr, opencode) receive nothing for letters.
    char utf8[8]{};
    size_t utf8Length = 0;
    BYTE keyboardState[256]{};
    GetKeyboardState(keyboardState);
    keyboardState[VK_CONTROL] = 0;
    keyboardState[VK_LCONTROL] = 0;
    keyboardState[VK_RCONTROL] = 0;
    wchar_t wide[8]{};
    const int wideLength = ToUnicodeEx(
        static_cast<UINT>(virtualKey),
        MapVirtualKeyW(static_cast<UINT>(virtualKey), MAPVK_VK_TO_VSC),
        keyboardState,
        wide,
        8,
        0,
        GetKeyboardLayout(0));
    if (wideLength > 0 && wide[0] >= 0x20 && wide[0] != 0x7F) {
        utf8Length = static_cast<std::size_t>(WideCharToMultiByte(
            CP_UTF8,
            0,
            wide,
            wideLength,
            utf8,
            sizeof(utf8),
            nullptr,
            nullptr));
    }

    const auto encoded =
        terminal_.encodeKey(*key, mods, repeated, utf8, utf8Length);
    if (!encoded.empty()) {
        writeToSession(encoded.data(), encoded.size());
    }
    // We handled this keydown; swallow the WM_CHAR TranslateMessage will
    // synthesize for text-like keys so it is not delivered twice.
    if (textLike) {
        suppressNextChar_ = true;
    }
    return true;
}

void DropDownWindow::updateMouseSelection(LPARAM mousePosition, bool begin) {
    RECT clientArea{};
    GetClientRect(window_, &clientArea);
    const int width = static_cast<int>(clientArea.right - clientArea.left);
    const int height = static_cast<int>(clientArea.bottom - clientArea.top);
    const int x = (std::clamp)(GET_X_LPARAM(mousePosition), 0, width - 1);
    const int y = (std::clamp)(GET_Y_LPARAM(mousePosition), 0, height - 1);
    const auto column = static_cast<std::uint16_t>(
        static_cast<int>(x / cellPitchX_));
    const auto row = static_cast<std::uint16_t>(
        static_cast<int>(y / cellPitchY_));
    const auto columns = static_cast<std::uint32_t>((std::max)(
        1, static_cast<int>(width / cellPitchX_)));
    const auto gestureCellWidth = static_cast<std::uint32_t>(cellPitchX_ + 0.5F);
    const auto gestureCellHeight = static_cast<std::uint32_t>(cellPitchY_ + 0.5F);
    const double gestureX = x * gestureCellWidth / cellPitchX_;
    const double gestureY = y * gestureCellHeight / cellPitchY_;
    const auto gestureScreenHeight = static_cast<std::uint32_t>(
        height * gestureCellHeight / cellPitchY_);
    if (begin) {
        terminal_.beginSelection(
            column,
            row,
            gestureX,
            gestureY,
            columns,
            gestureScreenHeight,
            gestureCellWidth);
    } else {
        terminal_.updateSelection(
            column,
            row,
            gestureX,
            gestureY,
            columns,
            gestureScreenHeight,
            gestureCellWidth);
    }
    InvalidateRect(window_, nullptr, FALSE);
}

bool DropDownWindow::forwardMouseEvent(
    GhosttyMouseAction action,
    bool hasButton,
    GhosttyMouseButton button,
    int x,
    int y) {
    if (session_ == nullptr) {
        return false;
    }
    RECT clientArea{};
    GetClientRect(window_, &clientArea);
    const auto encodedCellWidth = static_cast<std::uint32_t>(cellPitchX_ + 0.5F);
    const auto encodedCellHeight = static_cast<std::uint32_t>(cellPitchY_ + 0.5F);
    // Ghostty's mouse geometry uses integer cell sizes. Scale positions into
    // that geometry so fractional DirectWrite pitch does not accumulate a
    // column error across the row.
    const float encodedX = static_cast<float>(x) * encodedCellWidth / cellPitchX_;
    const float encodedY = static_cast<float>(y) * encodedCellHeight / cellPitchY_;
    const auto encodedScreenWidth = static_cast<std::uint32_t>(
        (clientArea.right - clientArea.left) * encodedCellWidth / cellPitchX_);
    const auto encodedScreenHeight = static_cast<std::uint32_t>(
        (clientArea.bottom - clientArea.top) * encodedCellHeight / cellPitchY_);
    const auto encoded = terminal_.encodeMouse(
        action,
        hasButton,
        button,
        encodedX,
        encodedY,
        currentModifiers(),
        encodedScreenWidth,
        encodedScreenHeight,
        encodedCellWidth,
        encodedCellHeight);
    if (encoded.empty()) {
        return false;
    }
    writeToSession(encoded.data(), encoded.size());
    InvalidateRect(window_, nullptr, FALSE);
    return true;
}

std::string DropDownWindow::hyperlinkAtPosition(int x, int y) {
    RECT clientArea{};
    GetClientRect(window_, &clientArea);
    if (x < 0 || y < 0 || x >= clientArea.right || y >= clientArea.bottom) {
        return {};
    }
    return terminal_.hyperlinkAt(
        static_cast<std::uint16_t>(static_cast<int>(x / cellPitchX_)),
        static_cast<std::uint16_t>(static_cast<int>(y / cellPitchY_)));
}

bool DropDownWindow::openHyperlinkAtPosition(int x, int y) {
    const std::string hyperlink = hyperlinkAtPosition(x, y);
    if (hyperlink.empty()) return false;

    const auto schemeEnd = hyperlink.find("://");
    if (schemeEnd == std::string::npos) return false;
    std::string scheme = hyperlink.substr(0, schemeEnd);
    std::transform(scheme.begin(), scheme.end(), scheme.begin(), [](char value) {
        return value >= 'A' && value <= 'Z'
            ? static_cast<char>(value - 'A' + 'a')
            : value;
    });
    if (scheme != "http" && scheme != "https") return false;

    const int wideLength = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        hyperlink.data(),
        static_cast<int>(hyperlink.size()),
        nullptr,
        0);
    if (wideLength <= 0) return false;
    std::wstring wideHyperlink(static_cast<std::size_t>(wideLength), L'\0');
    MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        hyperlink.data(),
        static_cast<int>(hyperlink.size()),
        wideHyperlink.data(),
        wideLength);
    return reinterpret_cast<INT_PTR>(ShellExecuteW(
        window_, L"open", wideHyperlink.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}
bool DropDownWindow::copySelectionToClipboard() {
    const std::string text = terminal_.selectedText();
    if (text.empty()) return false;
    if (!writeUtf8Clipboard(window_, text)) return false;
    terminal_.clearSelection();
    InvalidateRect(window_, nullptr, FALSE);
    return true;
}

void DropDownWindow::pasteClipboard() {
    if (session_ == nullptr || OpenClipboard(window_) == FALSE) return;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data != nullptr) {
        const auto* text = static_cast<const wchar_t*>(GlobalLock(data));
        if (text != nullptr) {
            const SIZE_T allocationBytes = GlobalSize(data);
            const std::size_t maximumLength = allocationBytes / sizeof(wchar_t);
            const wchar_t* terminator = std::wmemchr(text, L'\0', maximumLength);
            if (terminator == nullptr) {
                GlobalUnlock(data);
                CloseClipboard();
                return;
            }
            const std::size_t length = static_cast<std::size_t>(terminator - text);
            if (length > static_cast<std::size_t>(INT_MAX)) {
                GlobalUnlock(data);
                CloseClipboard();
                return;
            }
            const int wideLength = static_cast<int>(length);
            const int utf8Length = WideCharToMultiByte(
                CP_UTF8, 0, text, wideLength, nullptr, 0, nullptr, nullptr);
            std::string utf8(static_cast<std::size_t>(utf8Length), '\0');
            WideCharToMultiByte(
                CP_UTF8,
                0,
                text,
                wideLength,
                utf8.data(),
                utf8Length,
                nullptr,
                nullptr);
            GlobalUnlock(data);
            if (!utf8.empty()) {
                const auto encoded = terminal_.encodePaste(utf8);
                if (!encoded.empty()) {
                    writeToSession(encoded.data(), encoded.size());
                }
            }
        }
    }
    CloseClipboard();
}
