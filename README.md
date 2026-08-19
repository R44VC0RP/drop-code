# DropCode

A warm, drop-down AI coding terminal — for **macOS** and **Windows**.

![DropCode](docs/dropcode.png)

DropCode starts its terminal session when the app launches, so your agent is
ready before the panel appears.

- Tap the hotkey to toggle the panel.
- Launch OpenCode, Codex, Claude, Cursor, or any custom shell command.
- Adjust panel height and window opacity from the settings.
- Keep the colors and theme configured by the launched CLI.
- The panel is headless/borderless and slightly transparent.

## Platform support

| Platform | Stack                                                       | Location    |
| -------- | ----------------------------------------------------------- | ----------- |
| macOS    | Swift + [`libghostty`](https://ghostty.org) (AppKit)        | repo root   |
| Windows  | TypeScript + Electron + [xterm.js](https://xtermjs.org/) + `node-pty` (ConPTY) | [`windows/`](./windows) |

The two implementations are kept fully independent: the macOS Swift package
lives at the repo root, and the Windows app lives entirely under `windows/`.

---

## macOS

DropCode embeds `libghostty`. Ghostty.app is not required.

- Tap `Control+Command` to toggle the panel.
- Hold `Control+Command` to show it until you release the keys.
- Launch OpenCode, Codex, Claude, or any custom shell command.
- Adjust panel height and window opacity from the menu-bar settings.
- Keep the colors and theme configured by the launched CLI.

### Download (macOS)

Download a build from [GitHub Releases](https://github.com/R44VC0RP/drop-code/releases), unzip it, and move `DropCode.app` to Applications.

### Build (macOS)

Requires macOS 13 or newer, Xcode, and your chosen agent CLI on `PATH`.

```sh
./scripts/build-app.sh
open .build/DropCode.app
```

Builds are ad-hoc signed by default. To use an Apple signing identity:

```sh
SIGNING_IDENTITY="Apple Development: Your Name (XXXXXXXXXX)" ./scripts/build-app.sh
```

---

## Windows

A native-feeling Windows port. Instead of `libghostty` it uses the Windows
**ConPTY** backend, but keeps the same concept: an always-ready terminal panel
that drops down from the top of the screen so your agent is one keystroke away.

- Press `Ctrl+Space` to slide the panel down.
- Launch OpenCode, Codex, Claude, PowerShell, CMD, or any custom command.
- The panel is frameless/headless and slightly transparent; move the mouse to
  the top-right corner for the settings/hide controls.
- Renders true 24-bit color so the agent keeps its own theme.

### Requirements (Windows)

- Windows 10 1809 (build 17763) or newer (required for ConPTY).
- Your agent CLI on `PATH` (e.g. `opencode`, `codex`, `claude`).
- Node.js 20+ (only to build; end users get a packaged installer).
- **No C/C++ toolchain required** — `node-pty` ships prebuilt N-API binaries.

### Build (Windows)

```powershell
cd windows
npm install            # fetches prebuilt node-pty binaries
npm run icon           # generate assets/icon.png + assets/icon.ico
npm run build          # type-check, lint and test are also available
npm run dist           # produces an NSIS installer + portable .exe
```

See [`windows/README.md`](./windows/README.md) for full details, architecture,
and development instructions.

## License

See [LICENSE](./LICENSE) (macOS) and [`windows/LICENSE`](./windows/LICENSE) (Windows).
