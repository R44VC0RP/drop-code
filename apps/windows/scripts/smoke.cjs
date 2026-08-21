const { app, BrowserWindow } = require("electron");
const { join } = require("node:path");
const { writeFileSync } = require("node:fs");

app.disableHardwareAcceleration();

app.whenReady().then(async () => {
  const win = new BrowserWindow({
    width: 900,
    height: 500,
    show: false,
    webPreferences: { offscreen: true },
  });

  const errors = [];
  win.webContents.on("console-message", (_e, level, message) => {
    if (level >= 2) errors.push(message);
  });
  win.webContents.on("did-fail-load", (_e, code, desc) => {
    errors.push(`did-fail-load ${code}: ${desc}`);
  });

  await win.loadFile(join(__dirname, "../dist/index.html"));

  // Poll until the terminal surface is fully ready (WASM + fonts load async).
  let surfaceReady = false;
  for (let i = 0; i < 40; i++) {
    await new Promise((r) => setTimeout(r, 500));
    surfaceReady = await win.webContents
      .executeJavaScript(`!!window.__dropCode`)
      .catch(() => false);
    if (surfaceReady) break;
  }
  console.log("SURFACE_READY:", surfaceReady);

  const mount = await win.webContents
    .executeJavaScript(`(() => {
    const canvas = document.querySelector("canvas");
    const host = document.querySelector(".terminal-host");
    return {
      hasCanvas: !!canvas,
      hasBridge: !!window.dropBridge,
      hasSurface: !!window.__dropCode,
      canvasClient: canvas ? [canvas.clientWidth, canvas.clientHeight] : null,
      hostSize: host ? [host.clientWidth, host.clientHeight] : null,
    };
  })()`)
    .catch((e) => ({ error: String(e) }));
  console.log("MOUNT:", JSON.stringify(mount));

  // Write ANSI text with an explicit background, as used by terminal TUIs.
  await win.webContents
    .executeJavaScript(`(() => {
    window.__dropCode.write("\\x1b[48;2;80;90;100mDropCode\\x1b[0m on Windows\\r\\n> ");
    return true;
  })()`)
    .catch((e) => console.log("WRITE_ERROR:", String(e)));
  await new Promise((r) => setTimeout(r, 800));

  // Confirm ANSI cell backgrounds keep the configured 80% opacity.
  const pixels = await win.webContents
    .executeJavaScript(`(() => {
    const canvas = document.querySelector("canvas");
    const ctx = canvas.getContext("2d");
    const w = canvas.width, h = canvas.height;
    const data = ctx.getImageData(0, 0, w, h).data;
    let nonBg = 0, colored = 0, translucentAnsiBackground = 0;
    for (let i = 0; i < data.length; i += 4) {
      const r = data[i], g = data[i+1], b = data[i+2], a = data[i+3];
      if (a === 0) continue;
        if (r !== 20 || g !== 22 || b !== 28) {
          nonBg++;
          if (r > 60) colored++;
        }
        if (r === 80 && g === 90 && b === 100 && a === 204) translucentAnsiBackground++;
      }
    return { nonBg, colored, translucentAnsiBackground, w, h };
  })()`)
    .catch((e) => ({ error: String(e) }));
  console.log("PIXELS:", JSON.stringify(pixels));
  if (!pixels.translucentAnsiBackground) {
    errors.push("ANSI cell background did not use the configured opacity");
  }
  console.log("CONSOLE_ERRORS:", JSON.stringify(errors));

  try {
    const img = await win.webContents.capturePage();
    writeFileSync(join(__dirname, "../smoke.png"), img.toPNG());
    console.log("SCREENSHOT: smoke.png");
  } catch (e) {
    console.log("NO_SCREENSHOT:", e.message);
  }

  app.exit(0);
});
