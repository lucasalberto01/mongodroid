// Terminal simples do Alpine para o Mongodroid.
// Histórico de texto e tela alternativa monocromática.
import { Container, Column, Row, Card, Text, Button, hit, SoftKeyboard, keyboardHeight, nextKeyboardMode } from "hello:ui";
import { start, read, write, alive } from "hello:terminal";

const ink = 0x9fe0a8,
  background = 0x10141c;
const margin = 12,
  lineHeight = Math.max(28, fontHeight + 4),
  toolbarHeight = 62;
const columns = Math.max(20, Math.floor((appWidth - margin * 2) / fontAdvance));

let lines = [""],
  running = false,
  keyboard = true,
  mode = 0;
let pressed = "",
  gesture = null,
  scroll = 0,
  notice = "";
let blink = true,
  blinkTime = 0;

let screenMode = false;
let screenRows = [];
let cursorRow = 0,
  cursorCol = 0;
let escapeState = "",
  csiParams = "";
let screenHeight;
let lineCol = 0;
let lineDrawing = false;
const glyphs = { q: "-", x: "|", l: "+", k: "+", m: "+", j: "+", t: "+", u: "+", v: "+", w: "+", n: "+" };

function blankScreenRows() {
  return Array.from({ length: screenHeight }, () => "");
}

function visibleRows() {
  const bottom = keyboard ? appHeight - keyboardHeight : appHeight;
  return Math.max(1, Math.floor((bottom - appTop - toolbarHeight - 6) / lineHeight));
}

screenHeight = visibleRows();
running = start(columns, screenHeight);
if (!running) notice = "ALPINE UNAVAILABLE";

function applyCsi(command, params) {
  if (params === "?1049") {
    if (command === "h") {
      screenMode = true;
      screenRows = blankScreenRows();
      cursorRow = cursorCol = 0;
      scroll = 0;
    } else if (command === "l") screenMode = false;
    return;
  }
  if (!/^[\d;]*$/.test(params)) return;
  const [value, second] = params.split(";").map(Number);
  const count = value || 1;
  if (!screenMode) {
    if (command === "K" && !value) lines[lines.length - 1] = lines[lines.length - 1].slice(0, lineCol);
    return;
  }

  switch (command) {
    case "H": case "f": cursorRow = count - 1; cursorCol = (second || 1) - 1; break;
    case "d": cursorRow = count - 1; break;
    case "G": cursorCol = count - 1; break;
    case "A": cursorRow -= count; break;
    case "B": cursorRow += count; break;
    case "C": cursorCol += count; break;
    case "D": cursorCol -= count; break;
    case "X": {
      const row = screenRows[cursorRow];
      const length = Math.min(count, columns - cursorCol);
      screenRows[cursorRow] = row.slice(0, cursorCol).padEnd(cursorCol + length) + row.slice(cursorCol + length);
      break;
    }
    case "K": {
      const row = screenRows[cursorRow] || "";
      screenRows[cursorRow] = value === 2
        ? ""
        : value === 1
          ? " ".repeat(Math.min(cursorCol + 1, columns)) + row.slice(cursorCol + 1)
          : row.slice(0, cursorCol).padEnd(cursorCol);
      break;
    }
    case "J":
      if (value === 2) screenRows = blankScreenRows();
      else if (!value) {
        screenRows[cursorRow] = screenRows[cursorRow].slice(0, cursorCol);
        screenRows.fill("", cursorRow + 1);
      }
      break;
    default: return;
  }
  cursorRow = Math.max(0, Math.min(screenHeight - 1, cursorRow));
  cursorCol = Math.max(0, Math.min(columns - 1, cursorCol));
}

function putChar(ch) {
  if (screenMode) {
    if (ch === "\r") cursorCol = 0;
    else if (ch === "\n") cursorRow = Math.min(screenHeight - 1, cursorRow + 1);
    else if (ch === "\b") cursorCol = Math.max(0, cursorCol - 1);
    else if (ch >= " " && cursorCol < columns) {
      const row = screenRows[cursorRow];
      screenRows[cursorRow] = row.slice(0, cursorCol).padEnd(cursorCol) +
        (lineDrawing ? glyphs[ch] ?? ch : ch) + row.slice(cursorCol + 1);
      cursorCol++;
    }
    return;
  }
  if (ch === "\r") lineCol = 0;
  else if (ch === "\n") { lines.push(""); lineCol = 0; }
  else if (ch === "\b" || ch === "\x7f") {
    lineCol = Math.max(0, lineCol - 1);
    const last = lines.length - 1;
    const row = lines[last];
    lines[last] = row.slice(0, lineCol) + " " + row.slice(lineCol + 1);
  }
  else if (ch === "\t") lineCol = Math.min(columns, lineCol + 8 - lineCol % 8);
  else if (ch >= " " && ch !== "\x7f") {
    if (lineCol >= columns) { lines.push(""); lineCol = 0; }
    const last = lines.length - 1;
    const row = lines[last];
    lines[last] = row.slice(0, lineCol).padEnd(lineCol) + ch + row.slice(lineCol + 1);
    lineCol++;
  }
}

// A sequência pode começar em um read() e terminar no próximo.
function ansiFeed(text) {
  for (const ch of text) {
    if (escapeState === "osc" || escapeState === "osc-end") {
      escapeState = ch === "\x07" || (escapeState === "osc-end" && ch === "\\")
        ? "" : ch === "\x1b" ? "osc-end" : "osc";
    } else if (ch === "\x1b") {
      escapeState = "esc";
    } else if (escapeState === "esc") {
      escapeState = ch === "[" ? "csi" : ch === "]" ? "osc" : ch === "(" ? "charset" : ch === ")" ? "skip" : "";
      csiParams = "";
    } else if (escapeState === "charset" || escapeState === "skip") {
      if (escapeState === "charset") lineDrawing = ch === "0";
      escapeState = "";
    } else if (escapeState === "csi") {
      if (ch >= "@" && ch <= "~") {
        applyCsi(ch, csiParams);
        escapeState = "";
      } else if (csiParams.length < 64) csiParams += ch;
    } else putChar(ch);
  }
  if (lines.length > 500) lines.splice(0, lines.length - 500);
}

function toolbarKey(label, action) {
  return Button(label, { flex: 1, action, border: 2, borderColor: 0x2a3446, color: 0xdbe6f2, fill: pressed === action ? 0x2f4a6b : 0x1b2434 });
}

function sendKey(action) {
  if (!running) return;
  blink = true;
  blinkTime = Date.now();
  if (action === "key:\n") write("\r");
  else if (action.startsWith("key:")) write(action.slice(4));
  else if (action === "delete") write("\b");
  else if (action === "tab") write("\t");
  else if (action === "ctrlc") write("\x03");
  else if (action === "escape") write("\x1b");
  mode = nextKeyboardMode(mode, action);
}

function draw() {
  const rows = visibleRows();
  const keyboardTop = appHeight - keyboardHeight;
  scroll = Math.min(scroll, Math.max(0, lines.length - rows));
  const end = lines.length - scroll;
  const shown = screenMode ? screenRows.slice(0, rows) : lines.slice(Math.max(0, end - rows), end);
  const areaHeight = rows * lineHeight + 6;

  Container({ backgroundColor: background }, [
    Card({ margin: { horizontal: margin, top: 4 }, height: areaHeight, fill: background }, [
      Column(
        { padding: { horizontal: 4, top: 3 } },
        shown.map((line) => Text(line.slice(0, columns), { height: lineHeight, color: ink })),
      ),
    ]),
    notice && Text(notice, { margin: { top: areaHeight + 6 }, align: "center", color: 0xf0b0a0 }),
    Row({ margin: { horizontal: margin, top: areaHeight + 10 }, height: toolbarHeight, gap: 6 }, [
      toolbarKey("TAB", "tab"),
      toolbarKey("CTRL-C", "ctrlc"),
      toolbarKey("ESC", "escape"),
      toolbarKey(keyboard ? "HIDE" : "KEYS", "keys"),
    ]),
    !screenMode && running && blink &&
      scroll === 0 &&
      Card({
        x: margin + 4 + Math.min(lineCol, columns - 1) * fontAdvance,
        y: 7 + Math.max(0, shown.length - 1) * lineHeight,
        width: 2,
        height: lineHeight - 6,
        fill: ink,
      }),
    keyboard && SoftKeyboard({ y: keyboardTop - appTop, mode, pressed, submit: ["key:\n", "ENTER"] }),
  ]);
}

export function onTouch(phase, x, y) {
  if (phase === 4) {
    if (!running) return;
    if (!alive()) {
      running = false;
      notice = "SHELL EXITED";
      draw();
      return;
    }
    const chunk = read();
    if (chunk) {
      ansiFeed(chunk);
      draw();
      return;
    }
    const now = Date.now();
    if (!screenMode && scroll === 0 && now - blinkTime >= 500) {
      blinkTime = now;
      blink = !blink;
      draw();
    }
    return;
  }

  const action = hit(x, y);
  if (phase === 0) {
    pressed = action;
    gesture = { action, y, scroll };
  } else if (phase === 1 && !screenMode && !action && gesture) {
    const delta = Math.round((gesture.y - y) / lineHeight);
    scroll = Math.max(0, Math.min(Math.max(0, lines.length - visibleRows()), gesture.scroll + delta));
    draw();
  } else if (phase === 2 && gesture) {
    pressed = "";
    const released = gesture.action;
    gesture = null;
    if (released && released === action) {
      if (released === "keys") keyboard = !keyboard;
      else sendKey(released);
    }
    draw();
  } else if (phase === 3) {
    pressed = "";
    gesture = null;
    draw();
  }
}

draw();
