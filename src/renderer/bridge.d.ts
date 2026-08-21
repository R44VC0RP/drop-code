import type { AppSettings, SettingsUpdate } from "../shared/settings";

interface DropBridge {
  writeInput: (data: string) => void;
  resize: (cols: number, rows: number) => void;
  reset: () => void;
  onData: (callback: (data: string) => void) => () => void;
  onOpacity: (callback: (opacity: number) => void) => () => void;
  getSettings: () => Promise<AppSettings>;
  setSettings: (settings: SettingsUpdate) => Promise<{
    settings: AppSettings;
    error?: string;
  }>;
  closeSettings: () => void;
  closeWindow: () => void;
  minimizeWindow: () => void;
  terminalReady: () => void;
}

declare global {
  interface Window {
    dropBridge: DropBridge;
  }
}
