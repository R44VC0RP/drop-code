import { z } from "zod";
export const LAUNCHER_TYPES = ["opencode", "codex", "claude", "custom"] as const;

export type LauncherType = (typeof LAUNCHER_TYPES)[number];

export interface AppSettings {
  readonly panelHeightPercentage: number;
  readonly backgroundOpacity: number;
  readonly launcherType: LauncherType;
  readonly launcherCommand: string;
  readonly toggleAccelerator: string;
}

export const SettingsUpdateSchema = z.object({
  panelHeightPercentage: z.number().optional(),
  backgroundOpacity: z.number().optional(),
  launcherType: z.enum(LAUNCHER_TYPES).optional(),
  launcherCommand: z.string().optional(),
  toggleAccelerator: z.string().optional(),
});

export type SettingsUpdate = z.infer<typeof SettingsUpdateSchema>;

export function isLauncherType(value: string): value is LauncherType {
  // SAFETY: The `includes` check is safe because `LAUNCHER_TYPES` is a readonly array of string literals, and `value` is a string. If `value` is in `LAUNCHER_TYPES`, it must be one of the defined LauncherType values.
  return LAUNCHER_TYPES.includes(value as LauncherType);
}
