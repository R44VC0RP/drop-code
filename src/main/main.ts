import { app, BrowserWindow, globalShortcut, ipcMain, Menu, screen, Tray } from "electron";
import { join } from "node:path";
import {
  type AppSettings,
  loadSettings,
  saveSettings,
  fallbackShell,
  launcherStartupCommand,
} from "./config";
import { captureForegroundWindow, restorePreviousWindow } from "./focus";
import { TerminalSession } from "./terminal-session";
import { SettingsUpdateSchema, type SettingsUpdate } from "../shared/settings";

const WINDOW_MARGIN = 8;

let mainWindow: BrowserWindow | null = null;
let settingsWindow: BrowserWindow | null = null;
let tray: Tray | null = null;
let visible = false;
let settings: AppSettings = loadSettings();
let registeredToggleAccelerator: string | null = null;
const terminal = new TerminalSession(
  fallbackShell,
  () => launcherStartupCommand(settings),
  (data) => mainWindow?.webContents.send("pty:data", data),
);

function targetDisplay(): Electron.Display {
  return screen.getDisplayNearestPoint(screen.getCursorScreenPoint());
}

function panelHeight(): number {
  const { workArea } = targetDisplay();
  return Math.round((workArea.height * settings.panelHeightPercentage) / 100);
}

function createWindow(): BrowserWindow {
  const { workArea } = targetDisplay();
  const height = panelHeight();

  mainWindow = new BrowserWindow({
    width: workArea.width,
    height,
    x: 0,
    y: workArea.y - height - WINDOW_MARGIN,
    frame: false,
    transparent: true,
    resizable: true,
    alwaysOnTop: true,
    skipTaskbar: true,
    show: false,
    webPreferences: {
      preload: join(__dirname, "preload.cjs"),
      contextIsolation: true,
      nodeIntegration: false,
    },
  });

  mainWindow.setAlwaysOnTop(true, "screen-saver");

  void mainWindow.loadFile(join(__dirname, "../dist/index.html"));

  mainWindow.on("closed", () => {
    mainWindow = null;
  });

  return mainWindow;
}

function dockWindow() {
  if (!mainWindow) return;
  const { workArea } = targetDisplay();
  const height = panelHeight();
  mainWindow.setBounds({
    x: workArea.x,
    y: workArea.y,
    width: workArea.width,
    height,
  });
}

const SLIDE_IN_MS = 200;
const SLIDE_OUT_MS = 120;
let slideTimer: NodeJS.Timeout | null = null;

function stopSlide() {
  if (slideTimer) {
    clearInterval(slideTimer);
    slideTimer = null;
  }
}

function animateSlide(
  fromY: number,
  toY: number,
  duration: number,
  easing: (t: number) => number,
  onDone?: () => void,
) {
  if (!mainWindow) return;
  stopSlide();

  const { x, width } = mainWindow.getBounds();
  const start = Date.now();

  slideTimer = setInterval(() => {
    if (!mainWindow || mainWindow.isDestroyed()) {
      stopSlide();
      return;
    }
    const progress = Math.min(1, (Date.now() - start) / duration);
    const y = Math.round(fromY + (toY - fromY) * easing(progress));
    mainWindow.setBounds({ x, y, width, height: panelHeight() });

    if (progress >= 1) {
      stopSlide();
      onDone?.();
    }
  }, 16);
}

function showDrop() {
  if (!mainWindow) return;
  visible = true;
  captureForegroundWindow();
  const { workArea } = targetDisplay();
  const height = panelHeight();
  mainWindow.show();
  const fromY = workArea.y - height - WINDOW_MARGIN;
  const easeOutCubic = (t: number) => 1 - Math.pow(1 - t, 3);
  animateSlide(fromY, workArea.y, SLIDE_IN_MS, easeOutCubic);
  mainWindow.focus();
}

function hideDrop() {
  if (!mainWindow) return;
  visible = false;
  const { workArea } = targetDisplay();
  const height = panelHeight();
  const toY = workArea.y - height - WINDOW_MARGIN;
  const easeInCubic = (t: number) => t * t * t;
  animateSlide(workArea.y, toY, SLIDE_OUT_MS, easeInCubic, () => {
    if (!visible) {
      mainWindow?.hide();
      restorePreviousWindow();
    }
  });
}

function toggleDrop() {
  if (visible) hideDrop();
  else showDrop();
}

function setupIpc(): void {
  ipcMain.on("pty:input", (_event, data: string) => {
    terminal.write(data);
  });

  ipcMain.on("pty:resize", (_event, cols: number, rows: number) => {
    terminal.resize(cols, rows);
  });

  ipcMain.on("pty:reset", () => {
    terminal.restart();
  });
  ipcMain.on("terminal:ready", () => {
    terminal.markRendererReady();
    terminal.start();
  });

  ipcMain.on("window:close", () => app.quit());
  ipcMain.on("window:minimize", () => mainWindow?.minimize());

  ipcMain.handle("settings:get", () => settings);

  ipcMain.handle("settings:set", (_event, next: SettingsUpdate) => {
    const update = SettingsUpdateSchema.safeParse(next);
    if (!update.success) return { settings, error: "Settings contain an invalid value." };
    const nextSettings = { ...settings, ...update.data };
    if (
      nextSettings.toggleAccelerator !== settings.toggleAccelerator &&
      !registerToggleShortcut(nextSettings.toggleAccelerator)
    ) {
      return {
        settings,
        error: "That shortcut is unavailable or invalid. Choose a different combination.",
      };
    }
    applySettings(nextSettings);
    return { settings };
  });

  ipcMain.on("settings:close", () => settingsWindow?.close());
}

function applySettings(next: AppSettings): void {
  settings = saveSettings(next);
  if (mainWindow && !mainWindow.isDestroyed()) {
    mainWindow.webContents.send("settings:opacity", settings.backgroundOpacity);
  }
  dockWindow();
}

function resolveTrayIcon(): string {
  // Packaged: extraResources path. Dev: project assets dir.
  const packaged = app.isPackaged
    ? join(process.resourcesPath, "icon.ico")
    : join(__dirname, "../assets/icon.ico");
  return packaged;
}

function openSettings(): void {
  if (settingsWindow && !settingsWindow.isDestroyed()) {
    settingsWindow.focus();
    return;
  }
  settingsWindow = new BrowserWindow({
    width: 400,
    height: 400,
    resizable: false,
    minimizable: false,
    maximizable: false,
    title: "DropCode Settings",
    autoHideMenuBar: true,
    webPreferences: {
      preload: join(__dirname, "preload.cjs"),
      contextIsolation: true,
      nodeIntegration: false,
    },
  });
  void settingsWindow.loadFile(join(__dirname, "../dist/settings.html"));
  settingsWindow.on("closed", () => {
    settingsWindow = null;
  });
}

function setupTray(): void {
  tray = new Tray(resolveTrayIcon());
  tray.setToolTip("DropCode");
  const menu = Menu.buildFromTemplate([
    { label: "Show/Hide", click: toggleDrop },
    { label: "Restart Shell", click: () => terminal.restart() },
    { type: "separator" },
    { label: "Settings…", click: openSettings },
    { type: "separator" },
    { label: "Quit", click: () => app.quit() },
  ]);
  tray.setContextMenu(menu);
  tray.on("click", toggleDrop);
}

function setupHotkeys(): void {
  registerToggleShortcut(settings.toggleAccelerator);
}

function registerToggleShortcut(accelerator: string): boolean {
  if (accelerator === registeredToggleAccelerator) return true;

  const previous = registeredToggleAccelerator;
  if (previous) globalShortcut.unregister(previous);

  try {
    if (globalShortcut.register(accelerator, toggleDrop)) {
      registeredToggleAccelerator = accelerator;
      return true;
    }
  } catch {
    // Electron rejects malformed accelerator strings.
  }

  registeredToggleAccelerator = null;
  if (previous && globalShortcut.register(previous, toggleDrop)) {
    registeredToggleAccelerator = previous;
  }
  return false;
}

function requestSingleInstanceLock(): boolean {
  const got = app.requestSingleInstanceLock();
  if (!got) {
    app.quit();
    return false;
  }
  app.on("second-instance", () => {
    showDrop();
  });
  return true;
}

if (!requestSingleInstanceLock()) {
  process.exit(0);
}

app.whenReady().then(() => {
  createWindow();
  setupIpc();
  setupHotkeys();
  setupTray();
});

app.on("window-all-closed", () => {
  if (process.platform !== "darwin") app.quit();
});

app.on("will-quit", () => {
  globalShortcut.unregisterAll();
  terminal.stop();
});
