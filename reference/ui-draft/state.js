// Shared global state
export const state = {
  screen: "main",
  pressed: "",
  brightness: 255,
  writeFailed: false,
  networks: [],
  wifiMessage: "",
  scanPending: false,
  page: 0,
  selectedNetwork: "",
  password: "",
  keyboardMode: 0,
  connectionMessage: "",
  showPassword: false,
  link: {},
  linkNotice: "",
  settingsSaveFailed: false,
  lastLinkRefresh: 0,
  keyboardOpen: false,
  cursor: 0,
  caret: null,
  caretEpoch: 0,
  caretVisible: true,
  note: "",
  noteNotice: "",
  httpUrl: "https://example.com",
  httpNotice: "",
  httpPending: false,
  httpLines: [],
  httpPage: 0,
  dateInput: "",
  dateNotice: "",
  shownClockState: -1,
  monitorTab: "summary",
  monitorSort: "cpu",
  monitorPage: 0,
  monitorSample: undefined,
  monitorPrevious: undefined,
  monitorAt: -Infinity,
  monitorPreviousAt: 0,
  monitorHistory: [],
  telemetry: {},
  lastTelemetry: -5000,
  clockLabel: "",
  wifiIndicator: 0,
  brightnessPreview: 255,
  lastBrightnessWrite: 0,
  screenTimeout: 30000,
  lastActivity: 0,
  locked: false,
  displayOff: false,
  dragStart: null,
  dragOffset: 0,
  reloadNotice: "",
  pendingPower: "",
  cpuProfileNotice: "",
  settingsOffset: 0,
  filePath: "",
  fileRows: [],
  filePage: 0,
  fileMode: "",
  fileTarget: null,
  fileDraft: "",
  fileNotice: "",
  fileClipboard: null,
  noteBack: 0,
  scrollGesture: null,
  calcEntry: "0",
  calcAcc: null,
  calcOp: "",
  calcFresh: true,
  calcError: false,
};

// Constants
export const W = displayWidth;
export const background = 0xf4f4f0;
export const ink = 0x111111;
export const white = 0xffffff;
export const paper = 0xdededa;
export const launcherBackground = 0x182336;
export const launcherAccent = 0xc3d5f3;
export const dockHeight = 76;
export const dockY = displayHeight - dockHeight;
export const buttonHeight = 96;
export const fieldLeft = 48;
export const fieldInset = 18;
export const fieldAdvance = typeof fontAdvance === "number" ? fontAdvance : 18;
export const glyphHeight = typeof fontHeight === "number" ? fontHeight : 21;
export const keyRowHeight = 72;
export const keyboardTop = dockY - keyRowHeight * 5 - 12;
export const left = 72;
export const width = 576;
export const lockLeft = 72;
export const lockHandle = 92;
export const lockTravel = W - 144 - lockHandle;
export const lockY = displayHeight - 280;
