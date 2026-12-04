let appBarColor = -1;

function barBackground() {
  return screen === "package" && appBarColor !== -1
    ? appBarColor
    : theme.systemBar;
}

function barForeground(color) {
  const r = color >> 16,
    g = (color >> 8) & 255,
    b = color & 255;
  return 299 * r + 587 * g + 114 * b >= 140000 ? ink : white;
}

function MenuBar() {
  const charging = telemetry.batteryStatus === "Charging";
  const level = telemetry.battery;
  const surface = barBackground();
  const color = barForeground(surface);
  const batteryColor = charging
    ? color === white
      ? 0x81e59c
      : 0x116537
    : color;
  const batteryWidth = 34,
    batteryHeight = 16,
    terminalWidth = 3;
  const batteryX = W - 24 - terminalWidth - batteryWidth;
  const batteryY = 22,
    inset = 4;
  const labelY = Math.floor((statusBarHeight - glyphHeight) / 2);
  const levelLabel =
    showBatteryPercentage && Number.isFinite(level) ? `${level}%` : "";
  const labelX = levelLabel
    ? batteryX - 7 - levelLabel.length * fieldAdvance
    : batteryX;
  const drive = typeof storageMode === "function" && storageMode();
  const wifi = wifiIndicator === 2 ? "WIFI" : wifiIndicator === 1 ? "WIFI ON" : "WIFI OFF";
  const fill = Number.isFinite(level)
    ? Math.round(((batteryWidth - 2 * inset) * level) / 100) : 0;
  return Layer({ height: statusBarHeight, fill: surface, block: true }, [
    Text(clockLabel, { x: 24, y: labelY, color }),
    Layer({ x: 160, y: 21, width: 14, height: 14, fill: drive ? 0x2f7d4f : 0x8a97a8 }),
    Text(drive ? "PC" : "USB", { x: 182, y: labelY, color }),
    Text(wifi, { x: labelX - 24 - wifi.length * fieldAdvance, y: labelY, color }),
    Text(levelLabel, { x: labelX, y: labelY, color: batteryColor }),
    Layer({ x: batteryX, y: batteryY, width: batteryWidth + terminalWidth, height: batteryHeight }, [
      Layer({ width: batteryWidth, fill: batteryColor }),
      Layer({ x: 2, y: 2, width: batteryWidth - 4, height: batteryHeight - 4, fill: surface }),
      Layer({ x: batteryWidth, y: 5, width: terminalWidth, height: batteryHeight - 10, fill: batteryColor }),
      fill > 0 && Layer({ x: inset, y: inset, width: fill, height: batteryHeight - 2 * inset, fill: batteryColor }),
    ]),
    !Number.isFinite(level) && Text("?", { x: batteryX, y: labelY, width: batteryWidth,
      align: "center", color: batteryColor }),
  ]);
}

function DockBar() {
  const backActive = pressed === "navBack";
  const homeActive = pressed === "home";
  const home = screen === "main";
  const surface = barBackground();
  const color = barForeground(surface);
  return Row({ height: dockHeight, fill: surface, block: true }, [
    Drawing({ flex: 1, action: "recents" }, ({ x, y, width }) => {
      const center = x + Math.floor(width / 2);
      if (pressed === "recents" || screen === "recents") rect(center - 38, y + 12, 76, 52, 0x32435e);
      for (const offset of [-12, -2, 8]) rect(center + offset, y + 27, 4, 22, color);
    }),
    Drawing({ flex: 1, action: "home" }, ({ x, y, width, height }) => {
      const homeX = x + Math.floor(width / 2);
      if (homeActive) rect(homeX - 38, y + 12, 76, 52, 0x32435e);
      const radius = 11, centerY = y + Math.floor(height / 2);
      for (let dy = -radius; dy <= radius; dy++) {
        const halfWidth = Math.floor(Math.sqrt(radius * radius - dy * dy));
        rect(
          homeX - halfWidth,
          centerY + dy,
          halfWidth * 2 + 1,
          1,
          homeActive ? white : color,
        );
      }
    }),
    Drawing({ flex: 1, action: home ? "" : "navBack" }, ({ x, y, width }) => {
      const center = x + Math.floor(width / 2);
      if (backActive) rect(center - 38, y + 12, 76, 52, 0x32435e);
      for (let i = 0; i < 6; i++) {
        rect(center - 12 + i * 4, y + 36 - i * 4, 4, 4, backActive ? white : color);
        rect(center - 12 + i * 4, y + 36 + i * 4, 4, 4, backActive ? white : color);
      }
    }),
  ]);
}

function renderDock() {
  render(DockBar(), { ...uiViewport, y: dockY, height: dockHeight });
}

function WindowButton(y, label, action, active) {
  return Layer({ margin: { horizontal: 72 }, y, padding: 3, height: buttonHeight, fill: ink, action }, [
    Button(label, {
      fill: active ? ink : paper, labelY: 34, color: active ? white : ink }),
  ]);
}

function HomeTile({ action, label, color, icon, iconWidth = 8, iconRgba = false }) {
  const active = pressed === action;
  const fill = active ? 0x426082 : color;
  const scale = iconRgba ? 2 : 6;
  const size = iconWidth * scale;
  const image = iconRgba
    ? BitmapIcon(icon, { x: (80 - size) / 2, y: (80 - size) / 2, scale, background: fill })
    : Icon(icon, { x: (80 - size) / 2, y: (80 - size) / 2, scale, color: active ? white : ink, bitmapWidth: iconWidth });
  return Column({ flex: 1, action, alignItems: "center", padding: { top: 18 }, gap: 15 }, [
    Layer({ width: 80, height: 80, radius: 18, fill }, [image]),
    Text(label, { align: "center", color: white }),
  ]);
}
