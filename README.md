# DropCode

A warm, drop-down AI coding terminal for macOS.

![DropCode](docs/dropcode.png)

DropCode embeds [`libghostty`](https://ghostty.org) and starts its terminal
session when the app launches, so your agent is ready before the panel appears.
Ghostty.app is not required.

- Tap `Control+Command` to toggle the panel.
- Hold `Control+Command` to show it until you release the keys.
- Launch OpenCode, Codex, Claude, or any custom shell command.
- Set the default workspace and adjust panel height, centered width, and opacity.
- Command+Shift-click terminal links to open them in their default app.
- Automatically hide the panel when another app becomes active.
- Forward terminal completion requests to macOS desktop notifications.
- Keep the colors and theme configured by the launched CLI.

For OpenCode completion alerts, enable **Desktop notifications** in DropCode
and enable **Attention** in OpenCode settings. Other launchers work when they
emit standard OSC desktop-notification sequences.

## Download

Download a build from [GitHub Releases](https://github.com/R44VC0RP/drop-code/releases), unzip it, 
and move `DropCode.app` to Applications. 

```bash
cp -R .build/DropCode.app /Applications/
open /Applications/DropCode.app
```

You can then launch it from Spotlight like any other app.

## Build

Requires macOS 13 or newer, Xcode, and your chosen agent CLI on `PATH`.

```sh
./scripts/build-app.sh
open .build/DropCode.app
```

Builds are ad-hoc signed by default. To use an Apple signing identity:

```sh
SIGNING_IDENTITY="Apple Development: Your Name (XXXXXXXXXX)" ./scripts/build-app.sh
```
