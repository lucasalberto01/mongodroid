const screenTitles = {
  files: "FILES",
  settings: "SETTINGS",
  system: "POWER",
  powerDetails: "BATTERY AND KERNEL",
  cpuSettings: "CPU SETTINGS",
  confirmPower: "CONFIRM ACTION",
  about: "ABOUT",
  brightness: "DISPLAY",
  dateTime: "DATE AND TIME",
  timeout: "SCREEN TIMEOUT",
  wifi: "WIFI",
  details: "NETWORK DETAILS",
  password: "CONNECT TO WI-FI",
  monitor: "MONITOR",
  storage: "FILE TRANSFER",
};

function ScreenTitle(title) {
  return Card({ height: windowTitleHeight }, [Text(title, { x: fieldLeft, y: 26 })]);
}

function Launcher() {
  const pages = homePageCount();
  const tiles = homeTiles().map(HomeTile);
  const rows = [];
  for (let i = 0; i < tiles.length; i += 3) {
    const row = tiles.slice(i, i + 3);
    while (row.length < 3) row.push(Layer({ flex: 1 }));
    rows.push(Row({ height: 150, gap: 12 }, row));
  }
  return Layer({}, [
    Text("MONGODROID", { y: 214, align: "center", color: white }),
    Text("GALAXY A01", { y: 250, align: "center", color: launcherAccent }),
    homeNotice && Text(homeNotice, { y: 284, align: "center", color: white }),
    Column({ margin: { horizontal: 36, top: 320 }, gap: 16 }, rows),
    pages > 1 && Row({ y: dockY - 96, height: 96 }, [
      Layer({ flex: 1, action: "appsPrev" }), Layer({ flex: 1, action: "appsNext" }),
    ]),
    pages > 1 && Text(`<   ${homePage + 1} / ${pages}   >`, { y: dockY - 72, align: "center", color: white }),
  ]);
}

function ScreenContent() {
  switch (screen) {
    case "system": {
      const level = telemetry.battery == null ? "--" : `${telemetry.battery}%`;
      return Text(`${level}  ${telemetry.batteryStatus || "STATUS UNAVAILABLE"}`, { y: 194, align: "center" });
    }
    case "powerDetails":
      return PowerDetails();
    case "confirmPower":
      return Text(`${powerLabels[pendingPower]}?`, { y: 380, align: "center" });
    case "cpuSettings": {
      const profiles = ["ACTIVE PROFILE UNKNOWN", "ACTIVE SCHEDUTIL", "ACTIVE PERFORMANCE", "ACTIVE POWERSAVE"];
      const profile = typeof cpuProfile === "function" ? cpuProfile() : 0;
      return Layer({}, [Text(profiles[profile] || profiles[0], { y: 190, align: "center" }), Text(cpuProfileNotice, { y: 750, align: "center" })]);
    }
    case "storage":
      return TransferStatus();
    case "about":
      return AboutScreen();
    case "brightness":
      return Layer({}, [Text("BRIGHTNESS", { y: 275, align: "center" }), BrightnessSlider(), Text(batteryPercentageNotice, { y: 892, align: "center" })]);
    case "wifi":
      return WifiScreen();
    case "details":
      return WifiDetails();
    case "password":
      return PasswordScreen();
    case "files":
      return FilesScreen();
    case "dateTime":
      return DateTimeScreen();
    case "monitor":
      return MonitorScreen();
  }
}

function CurrentScreen() {
  if (screen === "recents") return RecentApps();
  if (screen === "image") return Drawing({}, () => fileViewer.draw());
  // Existing screens still express their controls in framebuffer coordinates.
  // Translate their origin inside the window without extending its clip or hit area.
  const atScreenOrigin = (children) => Layer({ y: -statusBarHeight, height: dockY }, children);
  if (screen === "main") return atScreenOrigin([Launcher()]);
  if (screen === "settings") {
    return Layer({}, [
      Column({ gap: spacing.settings.contentGap }, [ScreenTitle(screenTitles.settings), SettingsList()]),
      atScreenOrigin([ScrollIndicator()]),
    ]);
  }
  const profile = screen === "cpuSettings" && typeof cpuProfile === "function" ? cpuProfile() : 0;
  const saveNotice = (screen === "brightness" || screen === "timeout") && settingsSaveFailed;
  return Layer({}, [
    ScreenTitle(screenTitles[screen]),
    atScreenOrigin([
      ScreenContent(),
      saveNotice && Text("SETTINGS NOT SAVED", { y: 1160, align: "center" }),
      ScrollIndicator(),
      ...buttons[screen]
        .filter(([action]) => action !== "next" || networks.length > pageSize)
        .map(([action, label, y]) =>
          WindowButton(y, typeof label === "function" ? label() : label, action, action === pressed || action === `timeout:${screenTimeout / 1000}` || cpuProfiles[action] === profile),
        ),
      keyboardOpen && Keyboard(),
    ]),
  ]);
}

let recentApps = [];

function refreshRecentApps() {
  const next = typeof openApps === "function" ? openApps() : [];
  if (JSON.stringify(next) === JSON.stringify(recentApps)) return false;
  recentApps = next;
  return true;
}

function RecentApps() {
  return Column({ gap: 16 }, [
    ScreenTitle("RECENT APPS"),
    !recentApps.length && Text("NO OPEN APPS", { margin: { top: 36 }, align: "center" }),
    ...recentApps.map(({ id, name, pid }) => Row({
      height: 92, gap: 8, margin: { horizontal: fieldLeft },
    }, [
      Button(pid ? `${name}  -  PID ${pid}` : name, { flex: 1, action: `app:${id}` }),
      Button("X", { width: 88, action: `closeApp:${id}`, backgroundColor: 0xf0d2cf }),
    ])),
  ]);
}

function showRecents() {
  goHome();
  refreshRecentApps();
  navigate("recents");
}

function draw() {
  caret = null;
  caretEpoch = monotonicMs();
  caretVisible = true;
  Container({ backgroundColor: screenBackground(screen) }, [
    Column({}, [MenuBar(), Layer({ flex: 1 }, [CurrentScreen()]), DockBar()]),
  ]);
}

let screenTimeout = 30000;
let lastActivity = monotonicMs();
let locked = false,
  displayOff = false,
  dragStart = null,
  dragOffset = 0;
const lockLeft = 72,
  lockHandle = 92,
  lockTravel = W - 144 - lockHandle;
const lockY = displayHeight - 280;

function LockSlider() {
  return Layer({ x: lockLeft, y: lockY, width: W - 144, height: 100, fill: 0x333333 }, [Card({ x: dragOffset, width: lockHandle, fill: 0x4a90e2, action: "unlock" }, [Text(">", { x: 38, y: 39, color: white })])]);
}

function lockScreen() {
  scrollGesture = null;
  pressed = "";
  password = "";
  cursor = 0;
  keyboardOpen = false;
  showPassword = false;
  locked = true;
  dragStart = null;
  dragOffset = 0;
  displayOff = setScreenBlank(true, brightness);
  if (!displayOff) drawLock();
}

function drawLock() {
  Container({ backgroundColor: screenBackground("lock") }, [
    Text("TELA BLOQUEADA", { y: 460, align: "center", color: white }),
    Text("ARRASTE PARA DESBLOQUEAR", { y: lockY - 58, align: "center", color: white }),
    LockSlider(),
  ]);
}

let reloadNotice = "";
let lastFilesRefresh = 0;

function onTouch(phase, x, y) {
  if (phase === 10) {
    pressed = "";
    lastActivity = monotonicMs();
    showRecents();
    draw();
    return true;
  }
  if (phase === 8) {
    if (screen !== "package") return false;
    const changed = appBarColor !== x;
    appBarColor = x;
    const statusChanged = updateTelemetry(monotonicMs());
    if (changed || statusChanged) render(MenuBar());
    if (changed) renderDock();
    return changed || statusChanged;
  }
  if (phase === 7 || (phase === 5 && screen === "package")) {
    goHome();
    pressed = "";
    lastActivity = monotonicMs();
    if (phase === 7) {
      refreshAppTiles();
      draw();
      return true;
    }
  }
  if (phase === 6) {
    reloadNotice = "UI RELOAD FAILED";
    if (screen === "package") return false;
    draw();
    return true;
  }
  const now = monotonicMs();
  if (phase === 5) {
    lastActivity = now;
    if (displayOff) {
      drawLock();
      displayOff = !setScreenBlank(false, brightness);
      return !displayOff;
    }
    lockScreen();
    return !displayOff;
  }
  if (phase === 4 && !displayOff && screenTimeout > 0 && now - lastActivity >= screenTimeout) {
    lockScreen();
    return !displayOff;
  }
  if (displayOff) return false;
  if (phase <= 2) lastActivity = now;
  if (locked) {
    if (phase === 0 && hit(x, y) === "unlock") dragStart = x;
    if (dragStart === null) return false;
    if (phase === 1) {
      const offset = Math.max(0, Math.min(lockTravel, x - dragStart));
      if (offset === dragOffset) return false;
      dragOffset = offset;
    } else if (phase === 2 || phase === 3) {
      const unlock = phase === 2 && x - dragStart >= lockTravel * 0.9;
      dragStart = null;
      dragOffset = 0;
      if (unlock) {
        locked = false;
        draw();
        return true;
      }
    }
    uiLayers = render(LockSlider());
    return true;
  }
  if (screen === "image" && phase === 2 && !pressed && (y < statusBarHeight || y >= dockY)) return fileViewer.touch(3, x, y);
  if (screen === "image" && (phase === 4 || (!pressed && ((y >= statusBarHeight && y < dockY) || phase === 3)))) {
    const changed = fileViewer.touch(phase, x, y);
    if (phase !== 4) return changed;
    if (updateTelemetry(now)) {
      render(MenuBar());
      return true;
    }
    return changed;
  }
  if (phase === 4) {
    if (screen === "files" && !fileMode && !filesOnUSB() && !pressed && !fileTarget &&
        now - lastFilesRefresh >= 1000) {
      lastFilesRefresh = now;
      const previous = fileRows;
      refreshFiles();
      if (previous.length !== fileRows.length || fileRows.some((row, index) =>
        row.name !== previous[index].name || row.directory !== previous[index].directory ||
        row.size !== previous[index].size)) {
        draw();
        return true;
      }
    }
    if (screen === "recents" && refreshRecentApps()) {
      draw();
      return true;
    }
    if (screen === "main" && !pressed && refreshAppTiles()) {
      updateTelemetry(now);
      draw();
      return true;
    }
    const caretChanged = blinkCaret(now);
    const previousDrive = driveOn;
    const chromeChanged = updateTelemetry(now);
    if (chromeChanged) {
      if (previousDrive !== driveOn && screen === "files" && filesOnUSB()) {
        fileTarget = null;
        fileMode = "";
        keyboardOpen = false;
        refreshFiles();
        draw();
      } else if (previousDrive !== driveOn && screen === "storage") {
        storageNotice = "";
        draw();
      } else if (screen === "about" || screen === "system" || screen === "powerDetails") draw();
      else render(MenuBar());
    }
    if (screen === "monitor" && !pressed && sampleMonitor(now)) {
      draw();
      return true;
    }
    if (screen === "dateTime" && !pressed && (chromeChanged || (typeof clockState === "function" && clockState() !== shownClockState))) {
      draw();
      return true;
    }
    const updated = !pressed && (screen === "wifi" || screen === "details" || screen === "settings") && now - lastLinkRefresh >= 1000 && refreshLink();
    if (screen === "password" && connectionMessage === "CONNECTING" && !pressed) {
      const result = wifiConnection();
      if (result === 1) return false;
      if (typeof result === "string") {
        password = "";
        cursor = 0;
        keyboardOpen = false;
        showPassword = false;
        connectionMessage = "";
        if (!goBack()) screen = "wifi";
        refreshLink();
      } else {
        connectionMessage = result === -1
          ? "CONNECTION FAILED - CHECK PASSWORD OR SIGNAL"
          : "NO IP ADDRESS - CHECK THE ROUTER AND TRY AGAIN";
      }
      draw();
      return true;
    }
    if (screen !== "wifi" || !scanPending || pressed) {
      if (updated) draw();
      return updated || chromeChanged || caretChanged;
    }
    const result = wifiResults();
    if (result === null) {
      if (updated) draw();
      return updated || chromeChanged || caretChanged;
    }
    scanPending = false;
    networks = Array.isArray(result) ? result : [];
    wifiMessage = Array.isArray(result)
      ? result.length
        ? `${result.length} NETWORKS FOUND`
        : "NO NETWORKS FOUND - TRY SEARCH AGAIN"
      : "SEARCH FAILED - TRY AGAIN";
    draw();
    return true;
  }
  const scroll = scrollTouch(phase, x, y);
  if (scroll) {
    if (scroll === 2) draw();
    return scroll === 2;
  }
  if (phase === 2 || phase === 3) {
    const action = pressed;
    pressed = "";
    if (action === "slider") {
      if (phase === 2) brightnessPreview = brightnessAt(x);
      if (phase === 2 && (brightnessPreview !== brightness || writeFailed)) {
        writeFailed = !setBrightness(brightnessPreview);
        if (!writeFailed) brightness = brightnessPreview;
      }
      settingsSaveFailed = !displaySettings(screenTimeout, brightness);
      draw();
      return true;
    }
    if (!action) return false;
    if (phase === 2 && hit(x, y) === action) {
      if (componentPress(action)) {
        draw();
        return true;
      }
      if (action === "navBack" && keyboardOpen && !(screen === "files" && fileMode !== "editor")) {
        keyboardOpen = false;
      } else if (action === "navBack" && screen === "files" && (fileMode || filePath)) {
        keyboardOpen = false;
        if (fileMode) fileMode = "";
        else {
          filePath = filePath.split("/").slice(0, -1).join("/");
          filePage = 0;
        }
        fileNotice = "";
        refreshFiles();
      } else if (action === "recents") {
        if (screen === "image") fileViewer.close();
        keyboardOpen = false;
        password = "";
        if (screen === "recents") goHome();
        else showRecents();
      } else if (action.startsWith("closeApp:")) {
        if (typeof closeApp === "function") closeApp(action.slice("closeApp:".length));
        refreshRecentApps();
      } else if (action === "home" || action === "navBack") {
        if (screen === "image") fileViewer.close();
        password = "";
        cursor = 0;
        keyboardOpen = false;
        showPassword = false;
        pendingPower = "";
        if (action === "home") {
          goHome();
        } else if (!goBack()) {
          screen = "main";
        }
      } else if (action === "cancelPower") {
        pendingPower = "";
        goBack();
      } else if (action === "appsPrev" || action === "appsNext") {
        homePage = Math.max(0, Math.min(homePageCount() - 1, homePage + (action === "appsNext" ? 1 : -1)));
      } else if (action.startsWith("app:")) {
        if (typeof runApp === "function" && runApp(action.slice(4), screenTimeout)) {
          homeNotice = "";
          appBarColor = -1;
          navigate("package");
          render(MenuBar());
          renderDock();
          return true;
        }
        homeNotice = typeof openApps === "function" && openApps().length >= openAppLimit
          ? "CLOSE AN APP IN RECENTS" : "CANNOT OPEN APP";
        if (screen === "recents") goHome();
      } else if (action === "applyPower" && pendingPower) {
        const confirmed = pendingPower;
        pendingPower = "";
        goBack();
        power(confirmed);
      } else if (Object.hasOwn(powerLabels, action)) {
        pendingPower = action;
        navigate("confirmPower");
      } else if (action === "reloadUI") {
        reloadNotice = reloadUI() ? "RELOADING" : "NO UI UPLOADED";
      } else if (action === "about" || action === "brightness" || action === "system" || action === "settings") navigate(action);
      else if (action === "powerDetails") {
        refreshPowerDetails();
        navigate(action);
      } else if (action === "cpuSettings") {
        cpuProfileNotice = "";
        navigate("cpuSettings");
      } else if (action === "storage") {
        storageNotice = "";
        navigate("storage");
      } else if (action === "storageToggle") {
        if (typeof storageMode === "function") {
          const ok = storageMode(storageMode() ? 0 : 1);
          driveOn = Boolean(storageMode());
          storageNotice = ok ? "" : "USB MODE CHANGE FAILED";
        } else storageNotice = "BOOT UPDATE REQUIRED";
      } else if (Object.hasOwn(cpuProfiles, action)) {
        if (typeof cpuProfile !== "function") cpuProfileNotice = "BOOT UPDATE REQUIRED";
        else {
          const result = cpuProfile(cpuProfiles[action]);
          cpuProfileNotice = result === 1 ? "APPLIED AND SAVED" : result === 2 ? "APPLIED NOT SAVED" : "COULD NOT APPLY";
        }
      } else if (action === "files") {
        navigate("files");
        filePath = fileMode = fileNotice = "";
        filePage = 0;
        refreshFiles();
      } else if (action.startsWith("fileRow:")) {
        fileTarget = fileRows[filePage + Number(action.slice(8))];
        fileNotice = "";
        fileMode = "item";
      } else if (action.startsWith("file:") && typeof homeFiles === "function") {
        handleFileAction(action.slice(5));
        if (action === "file:folder" || action === "file:create") fileNotice = "ENTER A NAME";
      } else if (action === "monitor") {
        navigate("monitor");
        monitorTab = "summary";
        monitorSample = undefined;
        monitorHistory = [];
        sampleMonitor(now, true);
      } else if (action === "monitorSummary" || action === "monitorProcesses") {
        const tab = action === "monitorSummary" ? "summary" : "processes";
        if (tab !== monitorTab) {
          monitorTab = tab;
          monitorPage = 0;
          sampleMonitor(now, true);
        }
      } else if (action === "monitorSort") {
        monitorSort = monitorSort === "cpu" ? "rss" : "cpu";
        monitorPage = 0;
      } else if (action === "noteInput") keyboardOpen = true;
      else if (action === "saveNote") {
        fileNotice = homeFiles("write", filePath, fileTarget.name, fileDraft) ? "SAVED" : "SAVE FAILED";
      } else if (action === "timeout") navigate("timeout");
      else if (action === "batteryPercentage") {
        showBatteryPercentage = !showBatteryPercentage;
        batteryPercentageNotice = typeof batteryPercentageSetting !== "function" ? "SESSION ONLY" : batteryPercentageSetting(showBatteryPercentage) ? "" : "SETTING NOT SAVED";
      } else if (action === "dateTime") {
        dateNotice = "";
        navigate("dateTime");
      } else if (action === "syncTime") {
        dateNotice = typeof clockSync !== "function" ? "BOOT UPDATE REQUIRED" : clockSync() ? "" : "NTP NEEDS WIFI";
      } else if (action === "editTime") {
        keyboardMode = 0;
        dateInput = "";
        dateNotice = "";
        keyboardOpen = true;
      } else if (action === "clearTime") dateInput = "";
      else if (action === "applyTime") applyDateTime();
      else if (action === "displayBack") screen = "brightness";
      else if (action.startsWith("timeout:")) {
        screenTimeout = Number(action.slice(8)) * 1000;
        settingsSaveFailed = !displaySettings(screenTimeout, brightness);
      } else if (action.startsWith("network:")) {
        selectedNetwork = networks[page + Number(action.slice(8))];
        password = "";
        cursor = 0;
        keyboardOpen = false;
        showPassword = false;
        keyboardMode = 0;
        connectionMessage = "";
        navigate(link.ssid === selectedNetwork && link.wpa_state === "COMPLETED" ? "details" : "password");
      } else if (action === "details") {
        linkNotice = "";
        navigate("details");
      } else if (action === "toggle") {
        if (wifiControl(2)) {
          if (wifiStatus() === 1) startScan();
          else {
            networks = [];
            page = 0;
            scanPending = false;
            wifiMessage = "WI-FI IS OFF - TURN IT ON TO SEARCH";
          }
        } else wifiMessage = "WI-FI BUSY - TRY AGAIN IN A MOMENT";
      } else if (action === "disconnect" || action === "forget") {
        linkNotice = wifiControl(action === "forget" ? 1 : 0) ? (action === "forget" ? "PROFILE REMOVED" : "DISCONNECTED") : action === "forget" ? "NO PROFILE OR SAVE ERROR" : "CANNOT DISCONNECT";
      } else if (action === "input" && connectionMessage !== "CONNECTING") {
        const { start, value } = passwordField();
        const pos = Math.round((x - fieldLeft - fieldInset) / fieldAdvance);
        cursor = start + Math.max(0, Math.min(value.length, pos));
        keyboardOpen = true;
      } else if (action.startsWith("key:")) {
        if (screen === "dateTime") {
          if (dateInput.length < 12) dateInput += action.slice(4);
          dateNotice = "";
        } else if (screen === "files") {
          noteBack = 0;
          if (fileDraft.length < (fileMode === "editor" ? 8192 : 255)) fileDraft += action.slice(4);
          fileNotice = "";
           keyboardMode = nextKeyboardMode(keyboardMode, action);
        } else if (password.length < 63 && connectionMessage !== "CONNECTING") {
          password = password.slice(0, cursor) + action.slice(4) + password.slice(cursor);
          cursor++;
           keyboardMode = nextKeyboardMode(keyboardMode, action);
          connectionMessage = "";
        }
      } else if (action === "keyboard" || action === "shift") {
        keyboardMode = nextKeyboardMode(keyboardMode, action);
      } else if (action === "delete") {
        if (screen === "dateTime") {
          dateInput = dateInput.slice(0, -1);
          dateNotice = "";
        } else if (screen === "files") {
          noteBack = 0;
          fileDraft = fileDraft.slice(0, -1);
          fileNotice = "";
        } else if (cursor > 0) {
          password = password.slice(0, cursor - 1) + password.slice(cursor);
          cursor--;
          connectionMessage = "";
        }
      } else if (action === "show") {
        showPassword = !showPassword;
      } else if (action === "connect") {
        if (connectionMessage !== "CONNECTING") {
          if (password.length < 8) connectionMessage = "MINIMUM 8 CHARS";
          else if (wifiConnect(selectedNetwork, password)) {
            connectionMessage = "CONNECTING";
            keyboardOpen = false;
            showPassword = false;
          } else connectionMessage = "COULD NOT START - CHECK THE PASSWORD";
        }
      } else if (action === "wifi") {
        navigate("wifi");
        startScan();
      } else if (action === "scan") {
        if (!scanPending) startScan();
      } else if (action === "next") {
        if (networks.length) {
          const end = Math.max(0, networks.length - pageSize);
          page = page >= end ? 0 : Math.min(end, page + pageSize);
        }
      }
    }
    if (screen === "wifi" || screen === "details" || screen === "settings") refreshLink();
    draw();
    return true;
  }
  const target = hit(x, y);
  if (phase === 0) pressed = target;
  if (pressed === "slider") {
    const previous = brightnessPreview;
    brightnessPreview = brightnessAt(x);
    if ((phase === 0 || now - lastBrightnessWrite >= 50) && (brightnessPreview !== brightness || writeFailed)) {
      lastBrightnessWrite = now;
      writeFailed = !setBrightness(brightnessPreview);
      if (!writeFailed) brightness = brightnessPreview;
    }
    if (phase === 1 && previous === brightnessPreview) return false;
    render(BrightnessSlider());
    return true;
  }
  if (phase === 1 && pressed && pressed !== target) {
    pressed = "";
    draw();
    return true;
  }
  if (phase === 0 && pressed) {
    draw();
    return true;
  }
  return false;
}

const savedDisplay = displaySettings();
screenTimeout = savedDisplay.timeout;
brightness = savedDisplay.brightness;
writeFailed = !setBrightness(brightness);
updateTelemetry(monotonicMs());
refreshAppTiles();
draw();
