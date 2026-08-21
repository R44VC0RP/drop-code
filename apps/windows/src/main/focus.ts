import { execFile } from "node:child_process";

let previousPid: number | null = null;

const GET_FOREGROUND = `
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Foreground {
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
}
"@
$h = [Foreground]::GetForegroundWindow()
$pidOut = 0
[void][Foreground]::GetWindowThreadProcessId($h, [ref]$pidOut)
$pidOut
`;

function runPowershell(script: string): Promise<string> {
  return new Promise((resolve) => {
    execFile(
      "powershell.exe",
      ["-NoProfile", "-NonInteractive", "-Command", script],
      { windowsHide: true, timeout: 5000 },
      (error, stdout) => {
        if (error) {
          resolve("");
          return;
        }
        resolve(stdout.trim());
      },
    );
  });
}

export function captureForegroundWindow(): void {
  void runPowershell(GET_FOREGROUND).then((pid) => {
    const parsed = Number.parseInt(pid, 10);
    previousPid = Number.isFinite(parsed) && parsed > 0 ? parsed : null;
  });
}

export function restorePreviousWindow(): void {
  if (!previousPid) return;
  const pid = previousPid;
  previousPid = null;
  const script = `$p = Get-Process -Id ${pid} -ErrorAction SilentlyContinue; if ($p) { try { (New-Object -ComObject WScript.Shell).AppActivate($pid) | Out-Null } catch {} }`;
  void runPowershell(script);
}
