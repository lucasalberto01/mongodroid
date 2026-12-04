import { state, W, ink, white, launcherBackground, launcherAccent, dockY, dockHeight, fieldLeft, fieldAdvance, glyphHeight } from './state.js';

export function textAt(x, y, value, color) {
  [...value].forEach((letter, i) => keyText(x + i * fieldAdvance, y, letter, color));
}

export function drawCaret(x, y, height) {
  state.caret = { x, y, height };
  rect(x, y, 2, height, ink);
}

export function blinkCaret(now) {
  if (!state.keyboardOpen || !state.caret) return false;
  const visible = Math.floor((now - state.caretEpoch) / 500) % 2 === 0;
  if (visible === state.caretVisible) return false;
  state.caretVisible = visible;
  rect(state.caret.x, state.caret.y, 2, state.caret.height, visible ? ink : white);
  return true;
}

export function MenuBar() {
  const battery = state.telemetry.battery == null ? "--" : `${state.telemetry.battery}%`;
  const home = state.screen === "main";
  const color = home ? white : ink;
  const batteryX = W - 24 - battery.length * fieldAdvance;
  return [
    () => rect(0, 0, W, 60, home ? launcherBackground : white),
    () => {
      textAt(24, 19, state.clockLabel, color);
      const wifi = state.wifiIndicator === 2 ? "WIFI" : state.wifiIndicator === 1 ? "WIFI ON" : "WIFI OFF";
      textAt(batteryX - 32 - wifi.length * fieldAdvance, 19, wifi, color);
      textAt(batteryX, 19, battery, color);
    }
  ];
}

export function DockBar() {
  const backActive = state.pressed === "navBack";
  const homeActive = state.pressed === "home";
  const home = state.screen === "main";
  const backX = Math.floor(W / 4);
  const homeX = Math.floor(W * 3 / 4);
  return [
    () => rect(0, dockY, W, dockHeight, home ? launcherBackground : white),
    () => {
      if (!home) {
        if (backActive) rect(backX - 38, dockY + 12, 76, 52, launcherAccent);
        for (let i = 0; i < 6; i++) {
          rect(backX - 12 + i * 4, dockY + 36 - i * 4, 4, 4, ink);
          rect(backX - 12 + i * 4, dockY + 36 + i * 4, 4, 4, ink);
        }
      }
      if (homeActive) rect(homeX - 38, dockY + 12, 76, 52, home ? 0x32435e : launcherAccent);
      const radius = 11, centerY = dockY + Math.floor(dockHeight / 2);
      for (let dy = -radius; dy <= radius; dy++) {
        const halfWidth = Math.floor(Math.sqrt(radius * radius - dy * dy));
        rect(homeX - halfWidth, centerY + dy, halfWidth * 2 + 1, 1, home ? white : ink);
      }
    }
  ];
}

export function render(component) {
  component.forEach(drawPrimitive => drawPrimitive());
}

export const Box = (x, y, w, h, color) => () => rect(x, y, w, h, color);
export const Label = (y, value, color = ink) => () => text(y, value, color);
