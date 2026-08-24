#include "dropdown_window.h"

#include <exception>
#include <string>

#include <windows.h>

int WINAPI wWinMain(
    HINSTANCE instance,
    HINSTANCE,
    PWSTR,
    int) {
    try {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        DropDownWindow window(instance);
        return window.run();
    } catch (const std::exception& error) {
        const std::string message = error.what();
        const int requiredLength = MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            message.data(),
            static_cast<int>(message.size()),
            nullptr,
            0);
        std::wstring wideMessage(
            requiredLength > 0 ? static_cast<std::size_t>(requiredLength) : 0,
            L'\0');
        if (requiredLength > 0) {
            MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                message.data(),
                static_cast<int>(message.size()),
                wideMessage.data(),
                requiredLength);
        }

        MessageBoxW(
            nullptr,
            wideMessage.empty() ? L"DropCode Native failed to start." : wideMessage.c_str(),
            L"DropCode Native",
            MB_OK | MB_ICONERROR);
        return 1;
    }
}
