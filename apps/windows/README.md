# DropCode for Windows

A warm, drop-down AI coding terminal for **Windows**. This application lives in
the [DropCode repository](../../README.md) alongside the macOS Swift application.
The terminal emulator
itself is shared with [t3code](https://github.com/pingdotgg/t3code): it runs the
official `libghostty-vt` compiled to WebAssembly and renders to a Canvas, exactly
like t3code's web/Electron apps. The only Windows-specific piece is the PTY
transport, which is **ConPTY** via `node-pty`.

```
┌──────────────────────────── Electron main (dist-electron/main.cjs) ────────────────────────────┐
│  frameless always-on-top drop-down window   globalShortcut (Ctrl+Alt)   tray                    │
│  ConPTY transport: node-pty ──► IPC ──► renderer                                               │
└──────────────────────────────────────────────┬─────────────────────────────────────────────────┘
                                               │ pty:data / pty:input / pty:resize (IPC)
                                ┌──────────────▼──────────────┐
                                │  Renderer (Chromium)        │
                                │  GhosttyTerminalSurface     │  ← vendored from t3code (MIT)
                                │    ├ runtime.ts  (wasm)     │
                                │    ├ core.ts     (C ABI)    │
                                │    ├ renderer.ts (Canvas 2D)│
                                │    └ surface.ts  (input/IME)│
                                └─────────────────────────────┘
```

## How the terminal works

The terminal is a pure parser/emitter — `libghostty-vt` compiled to WASM
(`vendor/ghostty-vt.wasm`). It does **not** spawn processes; something must feed
it the CLI's byte stream. That's the transport:

- **Renderer** owns a `GhosttyTerminalSurface` (vendored verbatim from t3code).
  User input leaves via `onData`, grid changes via `onResize`.
- **Main process** runs the ConPTY shell through `node-pty` and bridges bytes
  over IPC. On Windows, `node-pty` uses ConPTY, so cmd / PowerShell / WSL all work.

## Getting started

Requires Node.js 22+, and on Windows a build toolchain for `node-pty`
(prebuilt binaries are downloaded automatically on `npm install`).

```powershell
npm install
npm run start   # builds main + preload + renderer, then launches Electron
```

Package an installer:

```powershell
npm run dist:win   # electron-builder NSIS installer in release/
```

The default shell is PowerShell 7 (`pwsh.exe`), falling back to Windows PowerShell
(`powershell.exe`) and then Command Prompt (`cmd.exe`) when unavailable. Use `SHELL_CMD`
to override the interactive shell executable, for example `cmd.exe` or `wsl.exe`. In Settings, select a launcher type
(`opencode`, `codex`, `claude`, or `custom`). A custom launcher runs the command entered
in **Custom command** as terminal input at startup.

## Interaction

- **`Ctrl+Alt+T`** toggles the drop-down panel
- The tray menu shows/hides the panel, restarts the shell, or quits.

## Layout

- `src/main/main.ts` — window, hotkey, tray, ConPTY (`node-pty`) transport, IPC.
- `src/preload/preload.ts` — `window.dropBridge` (input/resize/reset + data/exit).
- `src/renderer/main.ts` — mounts `GhosttyTerminalSurface` and wires the bridge.
- `src/renderer/terminal/ghostty/` — **vendored from t3code** (see below).
- `scripts/smoke.cjs` — headless Electron smoke test (no display required).

## Vendored code (t3code, MIT)

The terminal adapter under `src/renderer/terminal/ghostty/` (runtime, core,
renderer, surface, keyCodes), `src/renderer/terminal-links.ts`, and the Symbols
Nerd Font are copied from [pingdotgg/t3code](https://github.com/pingdotgg/t3code)
(`apps/web/src/terminal/ghostty/` and `apps/web/src/terminal-links.ts`), which is
MIT licensed. The `ghostty-vt.wasm` / `ghostty-write-pty.wasm` binaries are built
from Ghostty via t3code's `apps/web/scripts/build-libghostty-wasm.sh`. Font
license is in `fonts/LICENSE`.

Only the small shim modules (`src/renderer/lib/utils.ts`,
`src/renderer/appearanceFonts.ts`) were hand-written, to satisfy the adapter's
imports without pulling in the rest of t3code.

Full third-party license notices, including the distinct MIT license for the
vendored `libghostty-vt` WebAssembly artifacts, are in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

## Notes

- The CSP in `index.html` requires `'wasm-unsafe-eval'` for WebAssembly.
- `node-pty` must be unpacked from the asar (`asarUnpack`) — already configured.
- The Linux sandbox only verifies the renderer; the full PTY flow needs Windows
  (where `node-pty` builds/downloads its ConPTY binary).
