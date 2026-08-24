# DropCode

DropCode is a warm, drop-down AI coding terminal with platform-specific native
applications.

## Applications

- [`apps/macos`](apps/macos) is the native macOS application built with Swift and `libghostty-spm`.
- [`apps/windows`](apps/windows-native) is the Windows application built with Win32 and `libghostty-vt`.

Each application owns its own dependencies, build commands, tests, packaging,
and release artifacts. Run its commands from its application directory.

## Build

Build the macOS application on macOS:

```sh
cd apps/macos
./scripts/build-app.sh
```

Build the Windows application on Windows:

```powershell
cd apps/windows-native
./scripts/build.ps1
```