# DropCode

DropCode is a warm, drop-down AI coding terminal with platform-specific native
applications.

## Applications

- [`apps/macos`](apps/macos) is the native macOS application built with Swift
  and `libghostty-spm`.
- [`apps/windows`](apps/windows) is the Windows application built with Electron,
  ConPTY, and the Ghostty WebAssembly terminal adapter.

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
cd apps/windows
npm install
npm run start
```
