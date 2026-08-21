import assert from "node:assert/strict";
import test from "node:test";
import { isLauncherType, parseSettingsUpdate } from "../out/test/settings.js";

test("parses a complete settings update", () => {
  assert.deepEqual(
    parseSettingsUpdate({
      panelHeightPercentage: 60,
      backgroundOpacity: 0.75,
      launcherType: "claude",
      launcherCommand: "claude --resume",
      toggleAccelerator: "Control+Alt+C",
    }),
    {
      panelHeightPercentage: 60,
      backgroundOpacity: 0.75,
      launcherType: "claude",
      launcherCommand: "claude --resume",
      toggleAccelerator: "Control+Alt+C",
    },
  );
});

test("rejects malformed IPC settings values", () => {
  assert.equal(parseSettingsUpdate(null), null);
  assert.equal(parseSettingsUpdate([]), null);
  assert.equal(parseSettingsUpdate({ backgroundOpacity: "opaque" }), null);
  assert.equal(parseSettingsUpdate({ launcherType: "other" }), null);
  assert.equal(parseSettingsUpdate({ panelHeightPercentage: Number.NaN }), null);
});

test("accepts only configured launcher types", () => {
  assert.equal(isLauncherType("opencode"), true);
  assert.equal(isLauncherType("custom"), true);
  assert.equal(isLauncherType("terminal"), false);
});
