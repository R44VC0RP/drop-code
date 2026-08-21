import * as pty from "node-pty";

export class TerminalSession {
  private process: pty.IPty | null = null;
  private rendererReady = false;
  private pendingOutput = "";
  private cols = 120;
  private rows = 30;

  constructor(
    private readonly shell: () => string,
    private readonly startupCommand: () => string,
    private readonly sendOutput: (data: string) => void,
  ) {}

  start(launchConfiguredCommand = true): void {
    if (this.process) return;

    const executable = this.shell();
    let shellProcess: pty.IPty;
    try {
      shellProcess = pty.spawn(executable, [], {
        name: "xterm-256color",
        cols: this.cols,
        rows: this.rows,
        cwd: process.env.USERPROFILE || process.env.HOME || undefined,
        // SAFETY: node-pty accepts undefined environment values from Node's process environment.
        env: process.env as Record<string, string>,
      });
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error);
      this.emit(`\r\nUnable to start shell (${executable}): ${message}\r\n`);
      return;
    }

    this.process = shellProcess;
    shellProcess.onData((data) => {
      if (this.process === shellProcess) this.emit(data);
    });
    shellProcess.onExit(() => {
      if (this.process !== shellProcess) return;
      this.process = null;
      if (launchConfiguredCommand) this.start(false);
    });
    if (launchConfiguredCommand) shellProcess.write(`${this.startupCommand()}\r`);
  }

  markRendererReady(): void {
    this.rendererReady = true;
    if (this.pendingOutput.length > 0) {
      this.sendOutput(this.pendingOutput);
      this.pendingOutput = "";
    }
  }

  write(data: string): void {
    this.process?.write(data);
  }

  resize(cols: number, rows: number): void {
    this.cols = Math.max(1, Math.floor(cols));
    this.rows = Math.max(1, Math.floor(rows));
    if (!this.process) return;
    try {
      this.process.resize(this.cols, this.rows);
    } catch {
      // Resizing a terminal that has just exited is harmless.
    }
  }

  restart(): void {
    this.stop();
    this.start();
  }

  stop(): void {
    const shellProcess = this.process;
    this.process = null;
    if (!shellProcess) return;
    try {
      shellProcess.kill();
    } catch {
      // The PTY may have exited between the state check and kill.
    }
  }

  private emit(data: string): void {
    if (this.rendererReady) this.sendOutput(data);
    else this.pendingOutput += data;
  }
}
