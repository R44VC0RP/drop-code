import { app } from "electron";
import { join } from "node:path";
import { readFileSync, writeFileSync, mkdirSync, existsSync } from "node:fs";
import { spawnSync } from "node:child_process";
import {
  isLauncherType,
  type AppSettings,
  type LauncherType,
  type SettingsUpdate,
  SettingsUpdateSchema,
} from "../shared/settings";

export type { AppSettings, LauncherType } from "../shared/settings";

const DEFAULTS: AppSettings = {
  panelHeightPercentage: 40,
  backgroundOpacity: 0.9,
  launcherType: "opencode",
  launcherCommand: "opencode",
  toggleAccelerator: "CommandOrControl+Alt+T",
};

const DEFAULT_SHELL = process.env.SHELL_CMD || detectDefaultShell();

function configPath(): string {
  return join(app.getPath("userData"), "settings.json");
}

export function loadSettings(): AppSettings {
  try {
    const path = configPath();
    if (!existsSync(path)) return { ...DEFAULTS };
    const parsedSettings: SettingsUpdate = JSON.parse(readFileSync(path, "utf-8"));
    if (parsedSettings === null || Array.isArray(parsedSettings)) return { ...DEFAULTS };
    const update = SettingsUpdateSchema.safeParse(parsedSettings);
    if (!update.success) return { ...DEFAULTS };
    const launcherCommand = update.data.launcherCommand?.trim() || DEFAULTS.launcherCommand;
    return {
      panelHeightPercentage: clamp(
        update.data.panelHeightPercentage ?? DEFAULTS.panelHeightPercentage,
        20,
        100,
      ),
      backgroundOpacity: clamp(update.data.backgroundOpacity ?? DEFAULTS.backgroundOpacity, 0, 1),
      launcherType: parseLauncherType(update.data.launcherType, launcherCommand),
      launcherCommand,
      toggleAccelerator: update.data.toggleAccelerator?.trim() || DEFAULTS.toggleAccelerator,
    };
  } catch {
    return { ...DEFAULTS };
  }
}

export function saveSettings(settings: AppSettings): AppSettings {
  const sanitized: AppSettings = {
    panelHeightPercentage: clamp(settings.panelHeightPercentage, 20, 100),
    backgroundOpacity: clamp(settings.backgroundOpacity, 0, 1),
    launcherType: parseLauncherType(settings.launcherType, settings.launcherCommand),
    launcherCommand: settings.launcherCommand.trim() || DEFAULTS.launcherCommand,
    toggleAccelerator: settings.toggleAccelerator.trim() || DEFAULTS.toggleAccelerator,
  };
  try {
    mkdirSync(app.getPath("userData"), { recursive: true });
    writeFileSync(configPath(), JSON.stringify(sanitized, null, 2), "utf-8");
  } catch {
    /* persistence is best-effort */
  }
  return sanitized;
}

/** Returns the startup command for the selected launcher type. */
export function launcherStartupCommand(settings: AppSettings): string {
  return settings.launcherType === "custom" ? settings.launcherCommand : settings.launcherType;
}

export function fallbackShell(): string {
  return DEFAULT_SHELL;
}

function parseLauncherType(value: LauncherType | undefined, launcherCommand: string): LauncherType {
  if (value !== undefined && isLauncherType(value)) return value;
  return isLauncherType(launcherCommand) ? launcherCommand : "custom";
}

function detectDefaultShell(): string {
  for (const shell of ["pwsh.exe", "powershell.exe", "cmd.exe"]) {
    const result = spawnSync("where.exe", [shell], {
      stdio: "ignore",
      windowsHide: true,
    });
    if (result.status === 0) return shell;
  }
  return "cmd.exe";
}

function clamp(value: number, min: number, max: number): number {
  return Math.min(max, Math.max(min, value));
}
