cmake_minimum_required(VERSION 3.24)

project(DropCode LANGUAGES CXX)

include(CTest)

if(NOT WIN32)
    message(FATAL_ERROR "DropCode can only be built for Windows.")
endif()

include(FetchContent)

# libghostty-vt does not have stable releases yet. Keep upgrades explicit because
# its C API is still allowed to make breaking changes.
# Ghostty's Windows static archive does not bundle its SIMD dependencies yet.
# Isolate both Zig caches because reused caches can leave generated uucode tables
# locked on Windows, causing Zig to report FileBusy during libghostty-vt builds.
set(
    GHOSTTY_ZIG_BUILD_FLAGS
    "-Dsimd=false;--cache-dir;${CMAKE_BINARY_DIR}/ghostty-zig-cache;--global-cache-dir;${CMAKE_BINARY_DIR}/ghostty-zig-global-cache"
    CACHE STRING "" FORCE
)
FetchContent_Declare(
    ghostty
    GIT_REPOSITORY https://github.com/ghostty-org/ghostty.git
    GIT_TAG 08450e21e5a3ad94b62d1e67f9eda554dfa1c971
    GIT_SHALLOW FALSE
)
FetchContent_MakeAvailable(ghostty)

add_executable(
    DropCode
    WIN32
    src/main.cpp
    src/app_settings.cpp
    src/app_settings.h
    src/conpty_session.cpp
    src/conpty_session.h
    src/directwrite_terminal_renderer.cpp
    src/directwrite_terminal_renderer.h
    src/dropdown_window.cpp
    src/dropdown_window.h
    src/ghostty_terminal.cpp
    src/ghostty_terminal.h
    src/window_focus.cpp
    src/window_focus.h
    resources/app.rc
    resources/app.manifest
    resources/resource.h
)

target_compile_features(DropCode PRIVATE cxx_std_20)
target_compile_definitions(
    DropCode
    PRIVATE
    NOMINMAX
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(
    DropCode
    PRIVATE
    ghostty-vt-static
    advapi32
    d2d1
    dwrite
    dwmapi
    shell32
    user32
)

target_include_directories(
    DropCode
    PRIVATE
    "${CMAKE_SOURCE_DIR}/assets"
    "${CMAKE_SOURCE_DIR}/resources"
)

if(MSVC)
    set_property(
        TARGET DropCode
        PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    target_compile_options(DropCode PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(DropCode PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
    add_executable(
        DropCodeTests
        tests/ghostty_terminal_test.cpp
        src/ghostty_terminal.cpp
        src/ghostty_terminal.h
    )
    target_compile_features(DropCodeTests PRIVATE cxx_std_20)
    target_compile_definitions(
        DropCodeTests
        PRIVATE
        NOMINMAX
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(DropCodeTests PRIVATE ghostty-vt-static user32)
    if(MSVC)
        target_compile_options(DropCodeTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(DropCodeTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME DropCodeTests COMMAND DropCodeTests)

    add_executable(
        WindowFocusTests
        tests/window_focus_test.cpp
        src/window_focus.cpp
        src/window_focus.h
    )
    target_compile_features(WindowFocusTests PRIVATE cxx_std_20)
    target_compile_definitions(
        WindowFocusTests
        PRIVATE
        NOMINMAX
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(WindowFocusTests PRIVATE user32)
    if(MSVC)
        target_compile_options(WindowFocusTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(WindowFocusTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME WindowFocusTests COMMAND WindowFocusTests)

    add_executable(
        AppSettingsTests
        tests/app_settings_test.cpp
        src/app_settings.cpp
        src/app_settings.h
    )
    target_compile_features(AppSettingsTests PRIVATE cxx_std_20)
    target_compile_definitions(
        AppSettingsTests
        PRIVATE
        NOMINMAX
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(AppSettingsTests PRIVATE user32 advapi32)
    if(MSVC)
        target_compile_options(AppSettingsTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(AppSettingsTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME AppSettingsTests COMMAND AppSettingsTests)
endif()
