function refreshPowerDetails() {
  const next = typeof powerDetails === "function" ? powerDetails() : {};
  const changed = JSON.stringify(next) !== JSON.stringify(powerSnapshot);
  powerSnapshot = next;
  return changed;
}

function PowerDetails() {
  const data = powerSnapshot;
  const measurement = (value, unit, divisor, digits) =>
    Number.isFinite(value)
      ? `${(value / divisor).toFixed(digits)} ${unit}`
      : "--";
  const line = (label, value) => `${label}: ${value ?? "--"}`;
  const sources = (data.sources || []).filter(
    (source) => source.type !== "Battery" && source.name !== "battery",
  );
  const battery = [
    line("STATUS", telemetry.batteryStatus),
    line("LEVEL", measurement(telemetry.battery, "%", 1, 0)),
    line("TEMPERATURE", measurement(telemetry.batteryTemp, "C", 10, 1)),
    line("HEALTH", data.health),
    line("TECHNOLOGY", data.technology),
    line("VOLTAGE", measurement(data.voltage, "V", 1000000, 3)),
    line("CURRENT", measurement(data.current, "mA", 1000, 1)),
    line("AVG CURRENT", measurement(data.averageCurrent, "mA", 1000, 1)),
    line("POWER", measurement(data.power, "W", 1000000, 2)),
    line("CHARGE", measurement(data.charge, "mAh", 1000, 0)),
    line("FULL CHARGE", measurement(data.full, "mAh", 1000, 0)),
    line("DESIGN CHARGE", measurement(data.design, "mAh", 1000, 0)),
    line("CYCLES", data.cycles),
    line("ENERGY", measurement(data.energy, "Wh", 1000000, 2)),
    line("FULL ENERGY", measurement(data.energyFull, "Wh", 1000000, 2)),
    line("DESIGN ENERGY", measurement(data.energyDesign, "Wh", 1000000, 2)),
  ];
  const groups = [
    ["BATTERY", battery],
    [
      "EXTERNAL POWER",
      sources.length
        ? sources.map((source) => {
            const supply = [source.online ? "ONLINE" : "OFFLINE"];
            if (source.type) supply.push(source.type);
            if (source.online && Number.isFinite(source.currentMax))
              supply.push(
                `MAX ${measurement(source.currentMax, "mA", 1000, 0)}`,
              );
            return line(source.name.toUpperCase(), supply.join(" / "));
          })
        : ["--"],
    ],
    [
      "KERNEL SLEEP",
      [
        line("STATES", data.sleepStates),
        line("MEM MODE", data.memorySleep),
        line("WAKE IRQ", data.wakeIrq),
      ],
    ],
  ];
  const columns = Math.floor((W - 2 * fieldLeft) / fieldAdvance);
  return Column({ margin: { top: spacing.power.detailsTop, horizontal: fieldLeft }, gap: spacing.power.groupGap },
    groups.map(([heading, rows]) => Column({ height: 37 + rows.length * 32 }, [
      Text(heading, { height: 37, color: 0x426082 }),
      ...rows.map(row => Text(row.slice(0, columns), { height: 32 })),
    ])));
}

function TransferStatus() {
  const active = typeof storageMode === "function" && storageMode();
  return Layer({}, [
    Layer({ x: 150, y: 196, width: 22, height: 22, fill: active ? 0x2f7d4f : 0x8a97a8 }),
    Column({ margin: { top: spacing.transfer.statusTop } }, [
      Text(active ? "PC HAS THE DRIVE" : "PHONE HAS THE DRIVE", { height: 54, align: "center" }),
      Text(active ? "PHONE FILES ARE LOCKED" : "PC SEES A USB DRIVE",
        { height: 54, align: "center", color: active ? 0x98465b : 0x426082 }),
      Text("16 MB FAT16 VOLUME: HELLO", { height: 46, align: "center" }),
      Text(active ? "EJECT IN WINDOWS FIRST" : "TURN ON BEFORE COPYING",
        { align: "center", color: 0x42516a }),
    ]),
    storageNotice && Text(storageNotice, { y: 554, align: "center" }),
  ]);
}

function AboutScreen() {
  const temp = telemetry.batteryTemp == null ? "--" : (telemetry.batteryTemp / 10).toFixed(1);
  const status = wifiStatus();
  const wifi = status === 1 ? "WLAN0 UP" : status === 2 ? "WIFI OFF" :
    status < 0 ? "WIFI ERROR" : "WIFI STARTING";
  return Layer({}, [
    Column({ margin: { top: spacing.about.detailsTop } },
      ["GALAXY A01", "SAMSUNG KERNEL", "ARM32 INIT", "QUICKJS UI", wifi, `BATTERY TEMP ${temp} C`]
        .map(label => Text(label, { height: 54, align: "center" }))),
    reloadNotice && Text(reloadNotice, { y: 690, align: "center" }),
  ]);
}

function WifiScreen() {
  const connected = link.wpa_state === "COMPLETED";
  const visibleEnd = Math.min(networks.length, page + pageSize);
  const notice = link.saveFailed && !scanPending ? "WI-FI PROFILE NOT SAVED" :
    scanPending ? "SEARCHING FOR NETWORKS..." :
      networks.length ? `${networks.length} NETWORKS - ${page + 1}-${visibleEnd} SHOWN` :
        wifiMessage || "TAP SEARCH NETWORKS TO BEGIN";
  return Layer({}, [
    Text(link.stateLabel || "WI-FI STARTING", { y: 200, align: "center" }),
    connected && link.ssid && Text(`CONNECTED TO ${networkLabel(link.ssid)}`, { y: 240, align: "center" }),
    !connected && Text("SELECT A NETWORK TO CONNECT", { y: 240, align: "center" }),
    Text(notice, { y: 282, align: "center" }),
    Column({ margin: { top: wifiListY, horizontal: spacing.wifi.listMargin }, gap: spacing.listGap },
      networks.slice(page, page + pageSize).map((name, index) => {
        const action = `network:${index}`;
        return Button(networkLabel(name), { action, height: wifiRowHeight - spacing.listGap, color: white,
          fill: (connected && link.ssid === name) || pressed === action ? 0x388e3c : 0x424242 });
      })),
  ]);
}

function WifiDetails() {
  const rows = [
    link.stateLabel, link.ssid && networkLabel(link.ssid), link.ip && `IP ${link.ip}`,
    link.gateway && `GW ${link.gateway}`, link.dns1 && `DNS ${link.dns1}`,
    link.dns2 && `DNS ${link.dns2}`, link.bssid && `AP ${link.bssid.toUpperCase()}`,
    link.address && `MAC ${link.address.toUpperCase()}`, link.freq > 0 && `${link.freq} MHZ`,
    link.signal != null && `${link.signal} DBM`, link.key_mgmt, linkNotice,
  ];
  return Column({ margin: { top: spacing.wifi.detailsTop } },
    rows.filter(Boolean).map(value => Text(value, { height: 44, align: "center" })));
}

function updateTelemetry(now) {
  const time = new Date();
  const nextClock = `${String(time.getHours()).padStart(2, "0")}:${String(time.getMinutes()).padStart(2, "0")}`;
  const clockChanged = nextClock !== clockLabel;
  clockLabel = nextClock;
  const nextDrive = typeof storageMode === "function" && Boolean(storageMode());
  const driveChanged = driveOn !== nextDrive;
  driveOn = nextDrive;
  if (now - lastTelemetry < 2000) return clockChanged || driveChanged;
  lastTelemetry = now;
  const next = deviceStatus();
  const nextWifi =
    wifiStatus() !== 1 ? 0 : typeof wifiConnection() === "string" ? 2 : 1;
  const powerChanged = screen === "powerDetails" && refreshPowerDetails();
  const changed =
    clockChanged ||
    driveChanged ||
    nextWifi !== wifiIndicator ||
    next.battery !== telemetry.battery ||
    next.batteryStatus !== telemetry.batteryStatus ||
    powerChanged ||
    ((screen === "about" || screen === "powerDetails") &&
      next.batteryTemp !== telemetry.batteryTemp);
  wifiIndicator = nextWifi;
  telemetry = next;
  return changed;
}
const pageSize = 7,
  wifiListY = spacing.wifi.listTop,
  wifiRowHeight = 52;

function refreshLink() {
  lastLinkRefresh = monotonicMs();
  const details = wifiDetails();
  const radio = wifiStatus();
  const state =
    radio === 2
      ? "WI-FI OFF"
      : radio === 0
        ? "STARTING WI-FI"
        : radio < 0
          ? "WI-FI UNAVAILABLE"
          : details.state === 1
            ? "CONNECTING..."
            : details.wpa_state === "COMPLETED"
              ? details.ip
                ? "CONNECTED"
                : "CONNECTED - WAITING FOR IP"
              : "READY - SELECT A NETWORK";
  const next = { ...details, stateLabel: state };
  const changed = JSON.stringify(next) !== JSON.stringify(link);
  link = next;
  return changed;
}

function networkLabel(name) {
  return name
    .toUpperCase()
    .replace(/[^A-Z0-9 ._-]/g, "?")
    .slice(0, 24);
}

function startScan() {
  networks = [];
  page = 0;
  const radio = wifiStatus();
  if (radio !== 1) {
    scanPending = false;
    wifiMessage = radio === 2 ? "TURN WI-FI ON TO SEARCH" :
      radio === 0 ? "WI-FI IS STARTING" : "WI-FI IS UNAVAILABLE";
    return;
  }
  scanPending = wifiScan();
  wifiMessage = scanPending ? "SEARCHING FOR NETWORKS..." : "SEARCH COULD NOT START - TRY AGAIN";
}

let brightnessPreview = 255,
  lastBrightnessWrite = 0;

function brightnessAt(x) {
  return (
    16 + Math.round((Math.max(0, Math.min(width, x - left)) * 239) / width)
  );
}

function BrightnessSlider() {
  const value = pressed === "slider" ? brightnessPreview : brightness;
  const filled = Math.floor(((value - 16) * width) / 239);
  const backgroundColor = screenBackground("brightness");
  return Layer({}, [
    Layer({ y: 340, height: 35, backgroundColor }, [
      Text(writeFailed ? "WRITE FAILED" : String(value), { align: "center" }),
    ]),
    Layer({ x: left - 24, y: 450, width: width + 49, height: 160, action: "slider" }, [
      Layer({ x: 6, y: 52, width: width + 36, height: 56, backgroundColor }),
      Layer({ x: 24, y: 70, width, height: 20, fill: 0x5a6491 }),
      Layer({ x: 24, y: 70, width: filled, height: 20, fill: 0x38c864 }),
      Layer({ x: 6 + filled, y: 52, width: 36, height: 56,
        fill: pressed === "slider" ? 0x38c864 : white }),
    ]),
  ]);
}
