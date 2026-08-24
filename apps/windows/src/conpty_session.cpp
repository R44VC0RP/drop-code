#include "conpty_session.h"

#include <array>
#include <climits>
#include <filesystem>
#include <optional>
#include <shellapi.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

void closeHandle(HANDLE& handle) noexcept {
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        handle = INVALID_HANDLE_VALUE;
    }
}

std::optional<std::wstring> executablePathInDirectory(
    const std::filesystem::path& directory,
    std::wstring_view executable) {
    if (!directory.is_absolute()) return std::nullopt;
    std::filesystem::path candidate = directory / executable;
    if (!candidate.has_extension()) candidate += L".exe";
    const DWORD attributes = GetFileAttributesW(candidate.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return std::nullopt;
    }
    return candidate.lexically_normal().wstring();
}

std::optional<std::wstring> resolveExecutablePath(
    const std::wstring& commandLine) {
    int argumentCount = 0;
    wchar_t** arguments = CommandLineToArgvW(commandLine.c_str(), &argumentCount);
    if (arguments == nullptr || argumentCount == 0) return std::nullopt;
    const std::filesystem::path executable(arguments[0]);
    LocalFree(arguments);

    if (executable.has_parent_path()) {
        if (!executable.is_absolute()) return std::nullopt;
        return executablePathInDirectory(
            executable.parent_path(), executable.filename().wstring());
    }

    std::vector<std::filesystem::path> directories;
    wchar_t path[MAX_PATH]{};
    const DWORD applicationLength = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (applicationLength > 0 && applicationLength < ARRAYSIZE(path)) {
        directories.push_back(std::filesystem::path(path).parent_path());
    }
    const UINT systemLength = GetSystemDirectoryW(path, ARRAYSIZE(path));
    if (systemLength > 0 && systemLength < ARRAYSIZE(path)) {
        directories.emplace_back(path);
    }
    const UINT windowsLength = GetWindowsDirectoryW(path, ARRAYSIZE(path));
    if (windowsLength > 0 && windowsLength < ARRAYSIZE(path)) {
        directories.emplace_back(path);
    }

    const DWORD environmentLength = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (environmentLength > 1) {
        std::wstring environmentPath(environmentLength, L'\0');
        if (GetEnvironmentVariableW(
                L"PATH", environmentPath.data(), environmentLength) > 0) {
            std::size_t start = 0;
            while (start < environmentPath.size()) {
                const std::size_t end = environmentPath.find(L';', start);
                std::wstring entry = environmentPath.substr(start, end - start);
                if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"') {
                    entry = entry.substr(1, entry.size() - 2);
                }
                const std::filesystem::path directory(entry);
                if (!entry.empty() && directory.is_absolute()) {
                    directories.push_back(directory);
                }
                if (end == std::wstring::npos) break;
                start = end + 1;
            }
        }
    }

    for (const auto& directory : directories) {
        if (auto resolved = executablePathInDirectory(
                directory, executable.filename().wstring())) {
            return resolved;
        }
    }
    return std::nullopt;
}

bool createChildProcess(
    const std::wstring& commandLine,
    STARTUPINFOEXW& startup,
    PROCESS_INFORMATION& process) {
    const auto applicationPath = resolveExecutablePath(commandLine);
    if (!applicationPath.has_value()) return false;
    std::wstring mutableCommandLine = commandLine;
    return CreateProcessW(
               applicationPath->c_str(),
               mutableCommandLine.data(),
               nullptr,
               nullptr,
               FALSE,
               EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
               nullptr,
               nullptr,
               &startup.StartupInfo,
               &process) != FALSE;
}

} // namespace

ConPtySession::ConPtySession(
    std::uint16_t columns,
    std::uint16_t rows,
    const std::wstring& childCommandLine,
    OutputHandler outputHandler,
    ExitHandler exitHandler)
    : outputHandler_(std::move(outputHandler)),
      exitHandler_(std::move(exitHandler)) {
    HANDLE inputRead = INVALID_HANDLE_VALUE;
    HANDLE outputWrite = INVALID_HANDLE_VALUE;

    if (CreatePipe(&inputRead, &inputWrite_, nullptr, 0) == FALSE ||
        CreatePipe(&outputRead_, &outputWrite, nullptr, 0) == FALSE) {
        closeHandle(inputRead);
        closeHandle(inputWrite_);
        closeHandle(outputRead_);
        closeHandle(outputWrite);
        throw std::runtime_error("DropCode Native: failed to create ConPTY pipes");
    }

    const COORD size{
        static_cast<SHORT>((std::min)(columns, static_cast<std::uint16_t>(SHRT_MAX))),
        static_cast<SHORT>((std::min)(rows, static_cast<std::uint16_t>(SHRT_MAX)))};
    const HRESULT createResult = CreatePseudoConsole(
        size,
        inputRead,
        outputWrite,
        0,
        &pseudoConsole_);
    closeHandle(inputRead);
    closeHandle(outputWrite);
    if (FAILED(createResult)) {
        close();
        throw std::runtime_error("DropCode Native: failed to create ConPTY");
    }

    SIZE_T attributeBytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
    std::vector<std::byte> attributeStorage(attributeBytes);
    auto* attributes = reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(
        attributeStorage.data());
    if (InitializeProcThreadAttributeList(
            attributes,
            1,
            0,
            &attributeBytes) == FALSE ||
        UpdateProcThreadAttribute(
            attributes,
            0,
            PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
            pseudoConsole_,
            sizeof(pseudoConsole_),
            nullptr,
            nullptr) == FALSE) {
        DeleteProcThreadAttributeList(attributes);
        close();
        throw std::runtime_error(
            "DropCode Native: failed to configure ConPTY process attributes");
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = attributes;
    if (!createChildProcess(childCommandLine, startup, process_)) {
        wchar_t windowsDirectory[MAX_PATH]{};
        GetWindowsDirectoryW(windowsDirectory, ARRAYSIZE(windowsDirectory));
        const std::wstring windowsRoot(windowsDirectory);
        const std::wstring fallbackCommands[] = {
            L"\"" + windowsRoot +
                L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe\" -NoLogo",
            L"\"" + windowsRoot + L"\\System32\\cmd.exe\""};
        bool started = false;
        for (const std::wstring& fallbackCommand : fallbackCommands) {
            if (createChildProcess(fallbackCommand, startup, process_)) {
                started = true;
                break;
            }
        }
        if (!started) {
            DeleteProcThreadAttributeList(attributes);
            close();
            throw std::runtime_error(
                "DropCode Native: failed to start a child command in ConPTY");
        }
    }
    DeleteProcThreadAttributeList(attributes);
    closeHandle(process_.hThread);

    try {
        inputThread_ = std::thread(&ConPtySession::writeInput, this);
        outputThread_ = std::thread(&ConPtySession::readOutput, this);
    } catch (...) {
        close();
        throw;
    }
}

ConPtySession::~ConPtySession() {
    close();
}

void ConPtySession::enqueueInput(
    const std::uint8_t* bytes,
    std::size_t length) noexcept {
    constexpr std::size_t maximumPendingInputBytes = 1024 * 1024;
    if (bytes == nullptr || length == 0 || shuttingDown_) return;
    try {
        const std::scoped_lock lock(inputMutex_);
        if (shuttingDown_ || length > maximumPendingInputBytes -
                (std::min)(pendingInputBytes_, maximumPendingInputBytes)) {
            return;
        }
        pendingInput_.emplace_back(bytes, bytes + length);
        pendingInputBytes_ += length;
        inputReady_.notify_one();
    } catch (...) {
    }
}

void ConPtySession::writeInput() {
    for (;;) {
        std::vector<std::uint8_t> bytes;
        {
            std::unique_lock lock(inputMutex_);
            inputReady_.wait(lock, [this] {
                return shuttingDown_ || !pendingInput_.empty();
            });
            if (shuttingDown_) return;
            bytes = std::move(pendingInput_.front());
            pendingInput_.pop_front();
            pendingInputBytes_ -= bytes.size();
        }
        std::size_t offset = 0;
        while (offset < bytes.size() && !shuttingDown_) {
            DWORD written = 0;
            const DWORD chunk = static_cast<DWORD>((std::min)(
                bytes.size() - offset, static_cast<std::size_t>(MAXDWORD)));
            if (WriteFile(
                    inputWrite_, bytes.data() + offset, chunk, &written, nullptr) == FALSE ||
                written == 0) {
                return;
            }
            offset += written;
        }
    }
}

void ConPtySession::resize(
    std::uint16_t columns,
    std::uint16_t rows) noexcept {
    if (pseudoConsole_ != nullptr) {
        ResizePseudoConsole(
            pseudoConsole_,
            COORD{
                static_cast<SHORT>((std::min)(columns, static_cast<std::uint16_t>(SHRT_MAX))),
                static_cast<SHORT>((std::min)(rows, static_cast<std::uint16_t>(SHRT_MAX)))});
    }
}

void ConPtySession::readOutput() {
    std::array<std::uint8_t, 16 * 1024> buffer{};
    DWORD bytesRead = 0;
    while (ReadFile(
               outputRead_,
               buffer.data(),
               static_cast<DWORD>(buffer.size()),
               &bytesRead,
               nullptr) != FALSE) {
        if (bytesRead > 0) {
            // This runs on a raw std::thread: an exception here would call
            // std::terminate and kill the whole process.
            try {
                outputHandler_(buffer.data(), bytesRead);
            } catch (...) {
            }
        }
    }
    if (!shuttingDown_ && exitHandler_) {
        try {
            exitHandler_();
        } catch (...) {
        }
    }
}

void ConPtySession::close() noexcept {
    shuttingDown_ = true;
    inputReady_.notify_all();
    if (inputThread_.joinable()) {
        CancelSynchronousIo(inputThread_.native_handle());
        inputThread_.join();
    }
    closeHandle(inputWrite_);
    if (pseudoConsole_ != nullptr) {
        ClosePseudoConsole(pseudoConsole_);
        pseudoConsole_ = nullptr;
    }
    if (outputThread_.joinable()) {
        CancelSynchronousIo(outputThread_.native_handle());
        outputThread_.join();
    }
    closeHandle(outputRead_);
    closeHandle(process_.hProcess);
}
