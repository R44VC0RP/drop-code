#pragma once

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class ConPtySession final {
public:
    using OutputHandler = std::function<void(const std::uint8_t*, std::size_t)>;
    using ExitHandler = std::function<void()>;

    ConPtySession(
        std::uint16_t columns,
        std::uint16_t rows,
        const std::wstring& childCommandLine,
        OutputHandler outputHandler,
        ExitHandler exitHandler);
    ~ConPtySession();

    ConPtySession(const ConPtySession&) = delete;
    ConPtySession& operator=(const ConPtySession&) = delete;

    void enqueueInput(const std::uint8_t* bytes, std::size_t length) noexcept;
    void resize(std::uint16_t columns, std::uint16_t rows) noexcept;

private:
    void readOutput();
    void writeInput();
    void close() noexcept;

    HPCON pseudoConsole_ = nullptr;
    HANDLE inputWrite_ = INVALID_HANDLE_VALUE;
    HANDLE outputRead_ = INVALID_HANDLE_VALUE;
    PROCESS_INFORMATION process_{};
    std::atomic<bool> shuttingDown_{false};
    std::mutex inputMutex_;
    std::condition_variable inputReady_;
    std::deque<std::vector<std::uint8_t>> pendingInput_;
    std::size_t pendingInputBytes_ = 0;
    OutputHandler outputHandler_;
    ExitHandler exitHandler_;
    std::thread inputThread_;
    std::thread outputThread_;
};
