# DropCode for Windows

The native Windows implementation of DropCode. It is being built alongside the
existing Electron application so the working app remains available during the
migration.

## Current vertical slice

- Native Win32 borderless, topmost drop-down window.
- Configurable global shortcut, defaulting to ``Ctrl+` ``.
- Monitor-aware sizing and positioning.
- Native `libghostty-vt` terminal state linked through its C API.
- Native ConPTY session running a configurable child command.
- DirectWrite and Direct2D terminal renderer with Ghostty colors and cursor.
- Ghostty key encoding for navigation, editing, and function keys.
- Mouse text selection with Ghostty word/line multi-click semantics.
- Scrollback and Unicode copy/paste (`Ctrl+C`, `Ctrl+V`, `Ctrl+Shift+A`). A
  copied selection is cleared so the next `Ctrl+C` reaches the running app.
- Tray icon menu (Show/Hide, Restart Shell, settings, Quit) with the DropCode
  icon.
- Settings for launcher command, global hotkey, and opacity (40-100%) persisted
  to the registry under `HKCU\Software\DropCode`.
- Slide-in/slide-out panel animation.
- Edge and corner drag handles that resize the panel while keeping it centred
  on the screen.

Text is shaped by DirectWrite and drawn by Direct2D. Key sequences track the
live Ghostty terminal modes, including application cursor and Kitty keyboard
protocol modes.

## Prerequisites

- Visual Studio 2022 Build Tools with Desktop development with C++.
- CMake 3.24 or newer.
- Ninja.
- The Zig version required by the pinned Ghostty commit. Ghostty's build emits
  the exact supported version when an incompatible Zig executable is used.
- Git, for CMake `FetchContent`.

Run commands from this directory in a Visual Studio Developer PowerShell:

```powershell
./scripts/build.ps1
./out/build/windows-release/DropCode.exe
```

The script validates the toolchain and loads the Visual Studio developer
environment automatically when `cl.exe` is not already available. Use
`./scripts/build.ps1 -Configuration Debug` for a debug build.

## Child command

The ConPTY child command defaults to `pwsh.exe -NoLogo`. Set `SHELL_CMD` before
starting DropCode to use another executable or command line. The value is
passed to Windows unchanged, so arguments and quoting are supported:

```powershell
$env:SHELL_CMD = 'wsl.exe --cd ~'
./out/build/windows-release/DropCode.exe
```

For a persistent per-user setting, set the `ShellCmd` string value under
`HKCU\Software\DropCode`. `SHELL_CMD` takes precedence over that value.
If the configured command cannot start, the app falls back to Windows
PowerShell and then Command Prompt.

## Launcher and hotkey

DropCode starts `opencode` after opening its shell. Override it for one run with
`DROPCODE_LAUNCHER_CMD`, or persist a `LauncherCommand` string under
`HKCU\Software\DropCode`. Set `LaunchOnStart` to `0` in the same key to
open only the shell.

The global shortcut can be set with `DROPCODE_HOTKEY` or persisted as the
`ToggleHotkey` string. The environment variable takes precedence. Hotkeys use
forms such as `Ctrl+Space`, `Ctrl+Shift+F12`, or `Win+Backtick`; supported keys are
letters, digits, `Space`, `Backtick`, and `F1` through `F24`. Invalid values
fall back to ``Ctrl+` ``.

Launcher command and hotkey can also be changed from the tray icon menu.
The hotkey dialog records the shortcut as it is pressed, rather than requiring
the shortcut to be typed. Launcher changes restart the shell, while valid
hotkey changes take effect immediately. Leave the launcher command empty to
open only the configured shell. Tap the global shortcut to toggle the panel,
or hold it to show the panel only until the shortcut is released.

Ghostty is pinned in `CMakeLists.txt` because `libghostty-vt` does not yet have
a stable API release. Review its C API changes before updating that commit. The
initial static build disables Ghostty SIMD because its Windows archive does not
yet bundle the required SIMD dependencies.

## Architecture

- `src/dropdown_window.*`: Win32 window lifecycle, hotkey, monitor placement,
  focus restoration, and drop-down visibility.
- `src/app_settings.*`: defaults, environment/registry precedence, validation,
  and persistence for user settings.
- `src/ghostty_terminal.*`: ownership boundary around `libghostty-vt`.
- `src/conpty_session.*`: ConPTY process lifecycle and byte transport.
- `src/directwrite_terminal_renderer.*`: DirectWrite/Direct2D rendering of
  Ghostty terminal frames.
