import { contextBridge, ipcRenderer } from "electron";
import type { SettingsUpdate } from "../shared/settings";

const api = {
  writeInput: (data: string) => ipcRenderer.send("pty:input", data),
  resize: (cols: number, rows: number) => ipcRenderer.send("pty:resize", cols, rows),
  reset: () => ipcRenderer.send("pty:reset"),
  onData: (callback: (data: string) => void) => {
    const listener = (_event: Electron.IpcRendererEvent, data: string) => callback(data);
    ipcRenderer.on("pty:data", listener);
    return () => ipcRenderer.removeListener("pty:data", listener);
  },
  onOpacity: (callback: (opacity: number) => void) => {
    const listener = (_event: Electron.IpcRendererEvent, opacity: number) => callback(opacity);
    ipcRenderer.on("settings:opacity", listener);
    return () => ipcRenderer.removeListener("settings:opacity", listener);
  },
  getSettings: () => ipcRenderer.invoke("settings:get"),
  setSettings: (settings: SettingsUpdate) => ipcRenderer.invoke("settings:set", settings),
  closeSettings: () => ipcRenderer.send("settings:close"),
  closeWindow: () => ipcRenderer.send("window:close"),
  minimizeWindow: () => ipcRenderer.send("window:minimize"),
  terminalReady: () => ipcRenderer.send("terminal:ready"),
};

contextBridge.exposeInMainWorld("dropBridge", api);

export type DropBridge = typeof api;
