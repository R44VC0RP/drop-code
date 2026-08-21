import "./settings.css";
import { LAUNCHER_TYPES } from "../shared/settings";

function clamp(value: number, min: number, max: number): number {
  return Math.min(max, Math.max(min, value));
}

async function main(): Promise<void> {
  const root = document.getElementById("root");
  if (!root) return;

  const settings = await window.dropBridge.getSettings();

  const heightSlider = document.createElement("input");
  heightSlider.type = "range";
  heightSlider.min = "20";
  heightSlider.max = "100";
  heightSlider.step = "5";
  heightSlider.value = String(settings.panelHeightPercentage);

  const heightValue = document.createElement("span");
  heightValue.textContent = `${settings.panelHeightPercentage}%`;

  const opacitySlider = document.createElement("input");
  opacitySlider.type = "range";
  opacitySlider.min = "20";
  opacitySlider.max = "100";
  opacitySlider.step = "5";
  opacitySlider.value = String(Math.round(settings.backgroundOpacity * 100));

  const opacityValue = document.createElement("span");
  opacityValue.textContent = `${Math.round(settings.backgroundOpacity * 100)}%`;

  const commandField = document.createElement("input");
  commandField.type = "text";
  commandField.value = settings.launcherCommand;
  commandField.placeholder = "Command to run in the shell";

  const shortcutField = document.createElement("input");
  shortcutField.type = "text";
  shortcutField.value = formatAccelerator(settings.toggleAccelerator);
  shortcutField.placeholder = "Press a shortcut";
  shortcutField.readOnly = true;

  const shortcutStatus = document.createElement("span");
  shortcutStatus.className = "shortcut-status";
  let toggleAccelerator = settings.toggleAccelerator;

  const applyButton = document.createElement("button");
  applyButton.textContent = "Apply";

  const closeButton = document.createElement("button");
  closeButton.textContent = "Close";

  function row(labelText: string, ...controls: HTMLElement[]): HTMLDivElement {
    const wrap = document.createElement("div");
    wrap.className = "row";
    const label = document.createElement("label");
    label.textContent = labelText;
    wrap.append(label, ...controls);
    return wrap;
  }

  async function apply(): Promise<void> {
    const result = await window.dropBridge.setSettings({
      panelHeightPercentage: Number(heightSlider.value),
      backgroundOpacity: clamp(Number(opacitySlider.value) / 100, 0, 1),
      launcherType,
      launcherCommand: commandField.value.trim() || "opencode",
      toggleAccelerator,
    });
    shortcutStatus.textContent = result.error || "";
    if (result.error) {
      toggleAccelerator = result.settings.toggleAccelerator;
      shortcutField.value = formatAccelerator(toggleAccelerator);
    }
  }

  heightSlider.addEventListener("input", () => {
    heightValue.textContent = `${heightSlider.value}%`;
    void apply();
  });

  opacitySlider.addEventListener("input", () => {
    opacityValue.textContent = `${opacitySlider.value}%`;
    void apply();
  });

  applyButton.addEventListener("click", () => void apply());
  commandField.addEventListener("keydown", (event) => {
    if (event.key === "Enter") void apply();
  });
  shortcutField.addEventListener("keydown", (event) => {
    const accelerator = acceleratorFromEvent(event);
    if (!accelerator) return;
    event.preventDefault();
    toggleAccelerator = accelerator;
    shortcutField.value = formatAccelerator(accelerator);
    shortcutStatus.textContent = "";
  });
  closeButton.addEventListener("click", () => window.dropBridge.closeSettings());

  let launcherType = settings.launcherType;
  const launcherTypeSelect = document.createElement("select");
  for (const type of LAUNCHER_TYPES) {
    const option = document.createElement("option");
    option.value = type;
    option.textContent = type;
    option.selected = type === launcherType;
    launcherTypeSelect.append(option);
  }

  const customCommandRow = row("Custom shell command", commandField);
  launcherTypeSelect.addEventListener("change", () => {
    const selectedLauncherType = LAUNCHER_TYPES.find((type) => type === launcherTypeSelect.value);
    if (!selectedLauncherType) return;
    launcherType = selectedLauncherType;
    customCommandRow.hidden = launcherType !== "custom";
  });
  customCommandRow.hidden = launcherType !== "custom";

  root.append(
    row("Screen height", heightSlider, heightValue),
    row("Window opacity", opacitySlider, opacityValue),
    row("Launcher type", launcherTypeSelect),
    customCommandRow,
    row("Toggle shortcut", shortcutField),
    shortcutStatus,
    row("", applyButton, closeButton),
  );
}

function acceleratorFromEvent(event: KeyboardEvent): string | null {
  if (["Control", "Alt", "Shift", "Meta"].includes(event.key)) return null;

  const key = event.code.startsWith("Key")
    ? event.code.slice(3)
    : event.code.startsWith("Digit")
      ? event.code.slice(5)
      : event.key.length === 1
        ? event.key.toUpperCase()
        : event.key;
  const modifiers = [
    event.ctrlKey && "Control",
    event.metaKey && "Command",
    event.altKey && "Alt",
    event.shiftKey && "Shift",
  ].filter(Boolean);

  return modifiers.length ? [...modifiers, key].join("+") : null;
}

function formatAccelerator(accelerator: string): string {
  return accelerator
    .replace("CommandOrControl", navigator.platform.includes("Mac") ? "Cmd" : "Ctrl")
    .replaceAll("Control", "Ctrl")
    .replaceAll("Command", "Cmd")
    .replaceAll("Alt", navigator.platform.includes("Mac") ? "Option" : "Alt");
}

void main();
