import { state, W, fieldLeft, fieldAdvance, glyphHeight, white, ink } from './state.js';
import { textAt } from './components.js';
import { seg7Measure, seg7Draw } from './seg7.js';

const calcLeft = 54, calcGap = 12, calcTop = 382, calcKeyHeight = 176, calcRowGap = 14;
const calcKeyWidth = Math.floor((W - calcLeft * 2 - calcGap * 3) / 4);

const calcKeys = [
  { label: "C", code: "clear", style: "clear", col: 0, row: 0 },
  { label: "DEL", code: "del", style: "clear", col: 1, row: 0 },
  { label: "+/-", code: "neg", style: "clear", col: 2, row: 0 },
  { label: "/", code: "div", style: "op", col: 3, row: 0 },
  { label: "7", code: "7", style: "digit", col: 0, row: 1 },
  { label: "8", code: "8", style: "digit", col: 1, row: 1 },
  { label: "9", code: "9", style: "digit", col: 2, row: 1 },
  { label: "*", code: "mul", style: "op", col: 3, row: 1 },
  { label: "4", code: "4", style: "digit", col: 0, row: 2 },
  { label: "5", code: "5", style: "digit", col: 1, row: 2 },
  { label: "6", code: "6", style: "digit", col: 2, row: 2 },
  { label: "-", code: "sub", style: "op", col: 3, row: 2 },
  { label: "1", code: "1", style: "digit", col: 0, row: 3 },
  { label: "2", code: "2", style: "digit", col: 1, row: 3 },
  { label: "3", code: "3", style: "digit", col: 2, row: 3 },
  { label: "+", code: "add", style: "op", col: 3, row: 3 },
  { label: "0", code: "0", style: "digit", col: 0, row: 4, span: 2 },
  { label: ".", code: "dot", style: "digit", col: 2, row: 4 },
  { label: "=", code: "eq", style: "eq", col: 3, row: 4 },
];

function calcKeyRects() {
  return calcKeys.map(key => ({
    ...key,
    x: calcLeft + key.col * (calcKeyWidth + calcGap),
    y: calcTop + key.row * (calcKeyHeight + calcRowGap),
    width: calcKeyWidth * (key.span || 1) + calcGap * ((key.span || 1) - 1),
    height: calcKeyHeight,
  }));
}

function calcFormat(value) {
  if (!Number.isFinite(value)) return "ERR";
  const text = String(Math.round(value * 1e9) / 1e9);
  return text === "-0" || text.length > 13 ? (text === "-0" ? "0" : "ERR") : text;
}

function calcReset() {
  state.calcEntry = "0";
  state.calcAcc = null;
  state.calcOp = "";
  state.calcFresh = true;
  state.calcError = false;
}

function calcDigit(digit) {
  if (state.calcError) calcReset();
  if (state.calcFresh) {
    state.calcEntry = digit;
    state.calcFresh = false;
  } else if (state.calcEntry.replace(/[-.]/g, "").length < 12) {
    state.calcEntry += digit;
  }
}

function calcDot() {
  if (state.calcError) calcReset();
  if (state.calcFresh) {
    state.calcEntry = "0.";
    state.calcFresh = false;
  } else if (!state.calcEntry.includes(".")) state.calcEntry += ".";
}

function calcBackspace() {
  if (state.calcError) return calcReset();
  if (state.calcFresh && state.calcOp) {
    state.calcEntry = "0";
    return;
  }
  state.calcFresh = false;
  state.calcEntry = state.calcEntry.slice(0, -1);
  if (!state.calcEntry || state.calcEntry === "-") state.calcEntry = "0";
}

function calcNegate() {
  if (state.calcError || state.calcEntry === "0") return;
  state.calcEntry = state.calcEntry.startsWith("-") ? state.calcEntry.slice(1) : `-${state.calcEntry}`;
}

function calcCompute(a, op, b) {
  if (op === "add") return a + b;
  if (op === "sub") return a - b;
  if (op === "mul") return a * b;
  if (op === "div") return b === 0 ? NaN : a / b;
  return b;
}

function calcOperator(op) {
  if (state.calcError) return;
  if (state.calcOp && state.calcAcc !== null && !state.calcFresh) {
    state.calcEntry = calcFormat(calcCompute(state.calcAcc, state.calcOp, Number(state.calcEntry)));
    state.calcError = state.calcEntry === "ERR";
    state.calcAcc = state.calcError ? null : Number(state.calcEntry);
  } else if (state.calcAcc === null || !state.calcOp) {
    state.calcAcc = Number(state.calcEntry);
  }
  if (state.calcError) {
    state.calcOp = "";
    state.calcFresh = true;
    return;
  }
  state.calcOp = op;
  state.calcFresh = true;
}

function calcEquals() {
  if (state.calcError) return;
  if (state.calcOp && state.calcAcc !== null) {
    state.calcEntry = calcFormat(calcCompute(state.calcAcc, state.calcOp, Number(state.calcEntry)));
    state.calcError = state.calcEntry === "ERR";
  }
  state.calcAcc = null;
  state.calcOp = "";
  state.calcFresh = true;
}

export function calcKey(code) {
  if (code === "clear") calcReset();
  else if (code === "del") calcBackspace();
  else if (code === "neg") calcNegate();
  else if (code === "dot") calcDot();
  else if (code === "eq") calcEquals();
  else if (code.length === 1 && code >= "0" && code <= "9") calcDigit(code);
  else calcOperator(code);
}

function calcStyleColor(style, active) {
  if (active) return style === "eq" ? 0x2f4a63 : 0x426082;
  return style === "digit" ? 0xfdfdf7 : style === "op" ? 0xb4d3ff :
    style === "eq" ? 0x426082 : 0xffdf96;
}

function drawCalcSymbol(label, x, y, w, h, color) {
  const cx = x + Math.floor(w / 2), cy = y + Math.floor(h / 2), t = 8, arm = 30;
  if (label === "+") {
    rect(cx - arm, cy - Math.floor(t / 2), arm * 2, t, color);
    rect(cx - Math.floor(t / 2), cy - arm, t, arm * 2, color);
  } else if (label === "-") {
    rect(cx - arm, cy - Math.floor(t / 2), arm * 2, t, color);
  } else if (label === "=") {
    rect(cx - arm, cy - 18, arm * 2, t, color);
    rect(cx - arm, cy + 10, arm * 2, t, color);
  } else if (label === "*") {
    for (let i = -arm; i <= arm; i += 3) {
      rect(cx + i, cy + i, 5, 5, color);
      rect(cx + i, cy - i, 5, 5, color);
    }
  } else if (label === "/") {
    for (let i = -arm; i <= arm; i += 2) rect(cx + i, cy - i, 5, 5, color);
  }
}

export function drawCalc() {
  const panelX = fieldLeft, panelY = 170, panelW = W - fieldLeft * 2, panelH = 172;
  rect(panelX, panelY, panelW, panelH, ink);
  rect(panelX + 4, panelY + 4, panelW - 8, panelH - 8, 0x182336);
  if (state.calcOp && state.calcAcc !== null)
    textAt(panelX + 20, panelY + 18, `${calcFormat(state.calcAcc)} ${state.calcOp}`.slice(0, 30), 0x9fb4cd);
  const units = Math.max(1, seg7Measure(state.calcEntry, 1));
  const scale = Math.max(4, Math.min(12, Math.floor((panelW - 80) / units)));
  seg7Draw(state.calcEntry, panelX + panelW - 24, panelY + panelH - 20 - 9 * scale, scale, 0xc3d5f3);
  calcKeyRects().forEach(key => {
    const active = state.pressed === `calc:${key.code}`;
    rect(key.x, key.y, key.width, key.height, ink);
    rect(key.x + 3, key.y + 3, key.width - 6, key.height - 6, calcStyleColor(key.style, active));
    const color = active || key.style === "eq" ? white : ink;
    if (key.style === "digit" && key.label !== ".") {
      const s = 7;
      seg7Draw(key.label, key.x + Math.floor((key.width + seg7Measure(key.label, s)) / 2),
        key.y + Math.floor((key.height - 9 * s) / 2), s, color);
    } else if (key.label === ".") {
      rect(key.x + Math.floor(key.width / 2) - 4, key.y + Math.floor(key.height / 2) - 4, 8, 8, color);
    } else if ("+-*/=".includes(key.label)) {
      drawCalcSymbol(key.label, key.x, key.y, key.width, key.height, color);
    } else {
      textAt(key.x + Math.floor((key.width - key.label.length * fieldAdvance) / 2),
        key.y + Math.floor((key.height - glyphHeight) / 2), key.label, color);
    }
  });
}

export function hitCalc(x, y) {
  const key = calcKeyRects().find(key => x >= key.x && x < key.x + key.width &&
    y >= key.y && y < key.y + key.height);
  return key ? `calc:${key.code}` : "";
}
