const W = displayWidth;
const ink = 0x111111;
const white = 0xffffff;
const paper = 0xdededa;
const launcherAccent = 0xc3d5f3;
const statusBarHeight = typeof systemStatusHeight === "number" ? systemStatusHeight : 60;
const dockHeight = typeof systemDockHeight === "number" ? systemDockHeight : 76;
const dockY = displayHeight - dockHeight;
const windowTitleHeight = 74;
const buttonHeight = 96;
let telemetry = {},
  lastTelemetry = -5000;
let showBatteryPercentage = typeof batteryPercentageSetting !== "function" || batteryPercentageSetting();
let batteryPercentageNotice = "";
let clockLabel = "",
  wifiIndicator = 0;
let driveOn = false,
  storageNotice = "";
const left = 72,
  width = 576;
let screen = "main",
  pressed = "",
  brightness = 255,
  writeFailed = false;
let networks = [],
  wifiMessage = "",
  scanPending = false,
  page = 0;
let selectedNetwork = "",
  password = "",
  keyboardMode = 0,
  connectionMessage = "";
let showPassword = false;
let link = {},
  linkNotice = "";
let settingsSaveFailed = false;
let lastLinkRefresh = 0;
let keyboardOpen = false,
  cursor = 0;
let caret = null,
  caretEpoch = 0,
  caretVisible = true;

function blinkCaret(now) {
  if (!keyboardOpen || !caret) return false;
  const visible = Math.floor((now - caretEpoch) / 500) % 2 === 0;
  if (visible === caretVisible) return false;
  caretVisible = visible;
  rect(caret.x, caret.y, 2, caret.height, visible ? ink : white);
  return true;
}
let dateInput = "",
  dateNotice = "",
  shownClockState = -1;
let monitorTab = "summary",
  monitorSort = "cpu",
  monitorPage = 0;
let monitorSample,
  monitorPrevious,
  monitorAt = -Infinity,
  monitorPreviousAt = 0;
let monitorHistory = [];
const keyboardTop = dockY - keyboardHeight;
const fieldLeft = spacing.fieldMargin,
  fieldInset = spacing.fieldInset;
const fieldAdvance = typeof fontAdvance === "number" ? fontAdvance : 18;
const glyphHeight = typeof fontHeight === "number" ? fontHeight : 21;

// Stack-based navigation: back() returns to previous screen
const navigationStack = [];
function navigate(name) {
  if (screen) navigationStack.push(screen);
  screen = name;
}
function goBack() {
  if (navigationStack.length > 0) {
    screen = navigationStack.pop();
    return true;
  }
  return false;
}
function goHome() {
  navigationStack.length = 0;
  screen = "main";
}

function rgbaIconFromHex(encoded) {
  const pixels = new Uint8Array(encoded.length / 2);
  for (let i = 0; i < pixels.length; i++) pixels[i] = parseInt(encoded.slice(i * 2, i * 2 + 2), 16);
  return pixels;
}

const builtInTiles = [
  ["files", "Files", 0xffdf96, rgbaIconFromHex(builtinIconRgba.files), 32, true],
  ["settings", "Settings", 0xb4d3ff, rgbaIconFromHex(builtinIconRgba.settings), 32, true],
  ["monitor", "Monitor", 0xc3dcff, rgbaIconFromHex(builtinIconRgba.monitor), 32, true],
];

// Legacy packages without icon metadata retain a neutral launcher color.
const defaultPackageTileColor = 0xf0d0ff;
const defaultPackageTileIcon = rgbaIconFromHex(builtinIconRgba.default);

function packageIcon(app) {
  const pixels = app.iconPixels;
  if (pixels instanceof ArrayBuffer && pixels.byteLength === 32 * 32 * 4)
    return { bitmap: new Uint8Array(pixels), width: 32, rgba: true };
  return { bitmap: defaultPackageTileIcon, width: 32, rgba: true };
}

let installedTiles = [],
  homePage = 0,
  homeNotice = "",
  appCatalog = "";
const tilesPerPage = 10;

function refreshAppTiles() {
  if (typeof getAppCount !== "function" || typeof getApp !== "function") return false;
  const apps = Array.from({ length: getAppCount() }, (_, index) => getApp(index)).filter(Boolean);
  const catalog = JSON.stringify(apps);
  if (catalog === appCatalog) return false;
  appCatalog = catalog;
  installedTiles = apps.sort((a, b) => a.name.localeCompare(b.name)).map((app) => {
    const { bitmap, width, rgba } = packageIcon(app);
    const color = Number.isInteger(app.tileColor) ? app.tileColor : defaultPackageTileColor;
    return [`app:${app.id}`, app.name.slice(0, 18), color, bitmap, width, rgba];
  });
  homePage = Math.min(homePage, homePageCount() - 1);
  return true;
}

function homeTileList() {
  return [...builtInTiles, ...installedTiles];
}

function homePageCount() {
  return Math.ceil(homeTileList().length / tilesPerPage);
}

function homeTiles() {
  return homeTileList()
    .slice(homePage * tilesPerPage, (homePage + 1) * tilesPerPage)
    .map(([action, label, color, icon, iconWidth = 8, iconRgba = false]) => ({ action, label, color, icon, iconWidth, iconRgba }));
}

const powerLabels = {
  reboot: "REBOOT",
  recovery: "REBOOT INTO TWRP",
  poweroff: "POWER OFF",
};
let pendingPower = "";
let powerSnapshot = {};
let cpuProfileNotice = "";
const cpuProfiles = { cpuBalanced: 1, cpuPerformance: 2, cpuEconomy: 3 };
const cpuProfileLabels = ["UNKNOWN", "BALANCED", "PERFORMANCE", "ECONOMY"];
const settingsRows = [
  ["wifi", "Wi-Fi and network"],
  ["brightness", "Display"],
  ["dateTime", "Date and time"],
  ["cpuSettings", "Performance"],
  ["storage", "File transfer"],
  ["about", "About"],
  ["system", "Power"],
];
const settingsCardHeight = 80,
  settingsRowHeight = settingsCardHeight + spacing.settings.rowGap,
  settingsRowsTop = statusBarHeight + windowTitleHeight + spacing.settings.contentGap + glyphHeight + 2 * spacing.settings.headingMargin + spacing.settings.rowGap,
  settingsVisibleRows = Math.max(0, Math.floor((dockY - settingsRowsTop) / settingsRowHeight));

const buttons = {
  files: [],
  settings: [],
  system: [
    ["powerDetails", "BATTERY AND KERNEL", 270],
    ["cpuSettings", "CPU PROFILES", 382],
    ["brightness", "DISPLAY AND SCREEN TIMEOUT", 494],
    ["reboot", powerLabels.reboot, 646],
    ["poweroff", powerLabels.poweroff, 758],
    ["recovery", powerLabels.recovery, 870],
  ],
  powerDetails: [],
  cpuSettings: [
    ["cpuBalanced", "BALANCED", 360],
    ["cpuPerformance", "PERFORMANCE", 480],
    ["cpuEconomy", "ECONOMY", 600],
  ],
  storage: [["storageToggle", () => (typeof storageMode === "function" && storageMode() ? "RETURN DRIVE TO PHONE" : "EXPORT AS PENDRIVE"), 420]],
  confirmPower: [
    ["cancelPower", "CANCEL", 580],
    ["applyPower", "CONFIRM", 810],
  ],
  about: [["reloadUI", "RELOAD UI", 565]],
  brightness: [
    ["timeout", "SCREEN TIMEOUT", 650],
    ["batteryPercentage", () => `BATTERY PERCENTAGE: ${showBatteryPercentage ? "ON" : "OFF"}`, 768],
  ],
  dateTime: [
    ["syncTime", "SYNC NOW", 484],
    ["editTime", "SET MANUALLY", 612],
  ],
  timeout: [
    ["timeout:15", "15 SECONDS", 370],
    ["timeout:30", "30 SECONDS", 520],
    ["timeout:60", "1 MINUTE", 670],
    ["timeout:120", "2 MINUTES", 820],
    ["timeout:0", "NEVER", 970],
  ],
  wifi: [
    ["toggle", () => wifiStatus() === 1 ? "TURN WI-FI OFF" : wifiStatus() === 2 ? "TURN WI-FI ON" : wifiStatus() === 0 ? "WI-FI STARTING" : "WI-FI UNAVAILABLE", 712],
    ["details", "CONNECTION DETAILS", 822],
    ["scan", () => scanPending ? "SEARCHING..." : "SEARCH NETWORKS", 932],
    ["next", "MORE NETWORKS", 1042],
  ],
  details: [
    ["disconnect", "DISCONNECT", 760],
    ["forget", "FORGET", 870],
  ],
  password: [],
  monitor: [],
};

function textAt(x, y, value, color) {
  [...value].forEach((letter, i) => keyText(x + i * fieldAdvance, y, letter, color));
}

// A row-based viewport keeps text and touch targets aligned during a drag.
let scrollGesture = null;
function scrollLimit(view) {
  return Math.max(0, view.count - view.rows);
}

function scrollView(top, height, rows, count, get, set) {
  return { top, height, rows, count, get, set };
}

function activeScrollView() {
  if (screen === "wifi")
    return scrollView(
      wifiListY,
      wifiRowHeight,
      pageSize,
      networks.length,
      () => page,
      (v) => (page = v),
    );
  if (screen === "files" && !fileMode)
    return scrollView(
      fileListY,
      fileRowHeight,
      filesPerPage,
      fileRows.length,
      () => filePage,
      (v) => (filePage = v),
    );
  if (screen === "monitor" && monitorTab === "processes")
    return scrollView(
      405,
      62,
      monitorRows,
      monitorSample?.processes?.length || 0,
      () => monitorPage,
      (v) => (monitorPage = v),
    );
  if (screen === "settings") {
    return scrollView(
      settingsRowsTop,
      settingsRowHeight,
      settingsVisibleRows,
      settingsRows.length,
      () => settingsOffset,
      (v) => (settingsOffset = v),
    );
  }
  if (screen === "files" && fileMode === "editor") {
    const { lines, rows, lineHeight } = noteLayout(fileDraft);
    const limit = Math.max(0, lines.length - rows);
    return scrollView(
      noteTop + spacing.files.editorTextTop,
      lineHeight,
      rows,
      lines.length,
      () => limit - Math.min(limit, noteBack),
      (v) => (noteBack = limit - v),
    );
  }
  return null;
}

function ScrollIndicator() {
  const view = activeScrollView();
  if (!view || !scrollLimit(view)) return;
  const track = view.rows * view.height;
  const thumb = Math.max(20, Math.floor((track * view.rows) / view.count));
  const position = Math.round(((track - thumb) * view.get()) / scrollLimit(view));
  return Layer({ x: W - 32, y: view.top, width: 4, height: track, fill: paper }, [Layer({ y: position, height: thumb, fill: 0x426082 })]);
}

function scrollTouch(phase, x, y) {
  if (phase === 0) {
    const view = activeScrollView();
    scrollGesture = view && scrollLimit(view) && x >= fieldLeft && x < W - 24 && y >= view.top && y < view.top + view.rows * view.height ? { view, y, offset: view.get(), dragged: false } : null;
    return false;
  }
  if (!scrollGesture) return false;
  const { view, y: start, offset } = scrollGesture;
  const distance = start - y;
  if (phase !== 3 && Math.abs(distance) >= 12) scrollGesture.dragged = true;
  const dragged = scrollGesture.dragged;
  if (phase === 2 || phase === 3) scrollGesture = null;
  if (!dragged) return false;
  const wasPressed = Boolean(pressed);
  const before = view.get();
  pressed = "";
  if (phase !== 3) {
    view.set(Math.min(scrollLimit(view), Math.max(0, offset + Math.round(distance / view.height))));
  }
  return wasPressed || before !== view.get() ? 2 : 1;
}

let settingsOffset = 0;
function SettingsList() {
  const profile = typeof cpuProfile === "function" ? cpuProfile() : 0;
  const connected = link.wpa_state === "COMPLETED" && link.ip;
  const timeout = screenTimeout ? `${screenTimeout / 1000}s` : "Never";

  const subtitles = {
    wifi: connected ? `Connected  ${link.ip}` : link.stateLabel || "Checking Wi-Fi",
    brightness: `Brightness ${Math.round((brightness * 100) / 255)}%  Lock ${timeout}`,
    dateTime: `${clockLabel}  NTP and manual setup`,
    cpuSettings: cpuProfileLabels[profile] || cpuProfileLabels[0],
    storage: "USB drive shared with the PC",
    about: "Device info and Reload UI",
    system: "Restart, power off or TWRP",
  };

  const margin = spacing.settings.listMargin;
  return Column({ margin: { horizontal: margin }, gap: spacing.settings.rowGap }, [
    Text("Settings", { margin: { vertical: spacing.settings.headingMargin, horizontal: margin } }),
    ...settingsRows
      .slice(settingsOffset, settingsOffset + settingsVisibleRows)
      .map(([action, title]) =>
        Card({ action, height: settingsCardHeight, radius: 12, fill: pressed === action ? launcherAccent : white }, [
          Row({ alignItems: "center" }, [
            Column({ flex: 1, alignSelf: "start", padding: { left: 18, top: 16 } }, [
              Text(title, { height: 29 }),
              Text(subtitles[action] || "", { color: 0x42516a }),
            ]),
            Text(">", { width: 31 }),
          ]),
        ]),
      ),
  ]);
}
