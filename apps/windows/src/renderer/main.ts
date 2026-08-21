import "./index.css";
import { GhosttyTerminalSurface } from "./terminal/ghostty/surface";
import type { GhosttyTheme } from "./terminal/ghostty/core";

const THEME: GhosttyTheme = {
  foreground: { r: 220, g: 222, b: 226 },
  background: { r: 20, g: 22, b: 28 },
  cursor: { r: 240, g: 198, b: 116 },
  selectionBackground: "rgba(120, 140, 200, 0.35)",
};

async function main(): Promise<void> {
  const appEl = document.getElementById("app");
  if (!appEl) return;

  const bridge = window.dropBridge;
  const initialOpacity = (await bridge?.getSettings())?.backgroundOpacity ?? 0.8;

  const host = document.createElement("div");
  host.className = "terminal-host";
  appEl.append(host);

  const surface = await GhosttyTerminalSurface.create(host, {
    theme: { ...THEME, backgroundOpacity: initialOpacity },
    font: { family: "Consolas", size: 13 },
    onData: (data) => window.dropBridge?.writeInput(data),
    onResize: (cols, rows) => window.dropBridge?.resize(cols, rows),
    onSelectionChange: () => {},
    beforeKey: () => true,
    onLinkActivate: (text) => {
      const url = /^https?:\/\//i.test(text) ? text : `https://${text}`;
      window.open(url, "_blank");
    },
    onContextMenu: (event) => {
      event.preventDefault();
    },
  });

  surface.focus();

  if (bridge) {
    bridge.onData((data) => surface.write(data));
    bridge.onOpacity((opacity) => {
      surface.setTheme({ ...THEME, backgroundOpacity: opacity });
    });
    bridge.terminalReady();
  }

  // Debug/testing handle (also powers headless smoke tests).
  // SAFETY: the debug handle is intentionally attached to the browser global for smoke tests.
  Object.assign(window, { __dropCode: surface });
}

void main();
