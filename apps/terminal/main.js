// Terminal VT/xterm compacto do Alpine para o Mongodroid.
// Histórico com atributos ANSI e tela alternativa colorida.
import { Container, Column, Row, Card, Text, Button, Drawing, hit, SoftKeyboard, keyboardHeight, nextKeyboardMode } from "hello:ui";
import { start, read, write, resize, alive } from "hello:terminal";

const ink = 0x9fe0a8,
  background = 0x10141c;
const margin = 12,
  lineHeight = Math.max(28, fontHeight + 4),
  toolbarHeight = 62;
const columns = Math.max(20, Math.floor((appWidth - margin * 2) / fontAdvance));

let lines = [""],
  lineStyles = [[]],
  running = false,
  keyboard = true,
  mode = 0;
let pressed = "",
  gesture = null,
  scroll = 0,
  notice = "";
let blink = true,
  blinkTime = 0;

const ansiPalette = [
  0x20242e, 0xcd5c5c, 0x68b984, 0xe5c07b, 0x6da9e8, 0xc678dd, 0x56b6c2, 0xdbe0e8,
  0x606874, 0xff7777, 0x8fe6ae, 0xffdf8d, 0x8dc3ff, 0xe0a1ff, 0x80e8ec, 0xffffff,
];
let terminalFg = ink, terminalBg = -1, terminalBold = false, terminalUnderline = false, terminalReverse = false;
const styleFg = [ink], styleBg = [-1], styleBold = [false], styleUnderline = [false], styleReverse = [false];
const styleIds = new Map([[`${ink}:-1:0:0:0`, 0]]);
let currentStyle = 0;
let screenMode = false, cursorVisible = true, applicationCursorKeys = false;
let screenRows = [], screenStyles = [];
let cursorRow = 0, cursorCol = 0, savedCursorRow = 0, savedCursorCol = 0;
let escapeState = "", csiParams = "";
let screenHeight;
let lineCol = 0;
let lineDrawing = false;
const glyphs = { q: "-", x: "|", l: "+", k: "+", m: "+", j: "+", t: "+", u: "+", v: "+", w: "+", n: "+" };

function styleId() {
  const key = `${terminalFg}:${terminalBg}:${terminalBold ? 1 : 0}:${terminalUnderline ? 1 : 0}:${terminalReverse ? 1 : 0}`;
  if (styleIds.has(key)) return (currentStyle = styleIds.get(key));
  if (styleFg.length >= 1024) return (currentStyle = 0);
  currentStyle = styleFg.length;
  styleIds.set(key, currentStyle);
  styleFg.push(terminalFg);
  styleBg.push(terminalBg);
  styleBold.push(terminalBold);
  styleUnderline.push(terminalUnderline);
  styleReverse.push(terminalReverse);
  return currentStyle;
}

function xtermColor(index) {
  index = Math.max(0, Math.min(255, index | 0));
  if (index < 16) return ansiPalette[index];
  if (index >= 232) {
    const shade = 8 + (index - 232) * 10;
    return (shade << 16) | (shade << 8) | shade;
  }
  const value = index - 16;
  const steps = [0, 95, 135, 175, 215, 255];
  const red = steps[Math.floor(value / 36)];
  const green = steps[Math.floor(value / 6) % 6];
  const blue = steps[value % 6];
  return (red << 16) | (green << 8) | blue;
}

function setAnsiStyle(params) {
  const codes = params ? params.split(";").map((value) => Number(value || 0)) : [0];
  for (let i = 0; i < codes.length; i++) {
    const code = codes[i];
    if (code === 0) {
      terminalFg = ink; terminalBg = -1; terminalBold = terminalUnderline = terminalReverse = false;
    } else if (code === 1) terminalBold = true;
    else if (code === 22) terminalBold = false;
    else if (code === 4) terminalUnderline = true;
    else if (code === 24) terminalUnderline = false;
    else if (code === 7) terminalReverse = true;
    else if (code === 27) terminalReverse = false;
    else if (code >= 30 && code <= 37) terminalFg = ansiPalette[code - 30];
    else if (code >= 90 && code <= 97) terminalFg = ansiPalette[code - 90 + 8];
    else if (code === 39) terminalFg = ink;
    else if (code >= 40 && code <= 47) terminalBg = ansiPalette[code - 40];
    else if (code >= 100 && code <= 107) terminalBg = ansiPalette[code - 100 + 8];
    else if (code === 49) terminalBg = -1;
    else if ((code === 38 || code === 48) && codes[i + 1] === 5 && i + 2 < codes.length) {
      if (code === 38) terminalFg = xtermColor(codes[i + 2]);
      else terminalBg = xtermColor(codes[i + 2]);
      i += 2;
    } else if ((code === 38 || code === 48) && codes[i + 1] === 2 && i + 4 < codes.length) {
      const color = (Math.max(0, Math.min(255, codes[i + 2])) << 16) |
        (Math.max(0, Math.min(255, codes[i + 3])) << 8) |
        Math.max(0, Math.min(255, codes[i + 4]));
      if (code === 38) terminalFg = color;
      else terminalBg = color;
      i += 4;
    }
  }
  styleId();
}

function blankScreenRows() {
  screenStyles = Array.from({ length: screenHeight }, () => Array(columns).fill(0));
  return Array.from({ length: screenHeight }, () => " ".repeat(columns));
}

function visibleRows() {
  const bottom = keyboard ? appHeight - keyboardHeight : appHeight;
  return Math.max(1, Math.floor((bottom - appTop - toolbarHeight - 6) / lineHeight));
}

screenHeight = visibleRows();
running = start(columns, screenHeight);
if (!running) notice = "ALPINE UNAVAILABLE";

function setLineCell(rowIndex, col, ch, style = currentStyle) {
  const row = lines[rowIndex] || "";
  lines[rowIndex] = row.slice(0, col).padEnd(col) + ch + row.slice(col + 1);
  lineStyles[rowIndex][col] = style;
}

function clearScreenCells(row, first, last) {
  const chars = (screenRows[row] || " ".repeat(columns)).split("");
  for (let col = Math.max(0, first); col <= Math.min(columns - 1, last); col++) {
    chars[col] = " ";
    screenStyles[row][col] = 0;
  }
  screenRows[row] = chars.join("");
}

function scrollScreenUp(count) {
  count = Math.min(count, screenHeight);
  for (let i = 0; i < count; i++) {
    screenRows.shift();
    screenStyles.shift();
    screenRows.push(" ".repeat(columns));
    screenStyles.push(Array(columns).fill(0));
  }
}

function applyCsi(command, params) {
  if (params.startsWith("?")) {
    if (params === "?1049") {
      if (command === "h") {
        screenMode = true;
        screenRows = blankScreenRows();
        cursorRow = cursorCol = 0;
        scroll = 0;
      } else if (command === "l") screenMode = false;
    } else if (params === "?25") cursorVisible = command !== "l";
    else if (params === "?1") applicationCursorKeys = command === "h";
    return;
  }
  if (command === "m") { setAnsiStyle(params); return; }
  if (!/^[\d;]*$/.test(params)) return;
  const args = params === "" ? [] : params.split(";").map((value) => Number(value || 0));
  const value = args[0] || 0, second = args[1] || 0, count = value || 1;
  if (command === "n") {
    if (value === 5) write("\x1b[0n");
    else if (value === 6) write(`\x1b[${(screenMode ? cursorRow : 0) + 1};${(screenMode ? cursorCol : lineCol) + 1}R`);
    return;
  }
  if (!screenMode) {
    const last = lines.length - 1;
    if (command === "K") {
      if (value === 2) { lines[last] = ""; lineStyles[last] = []; }
      else if (value === 1) {
        lines[last] = " ".repeat(Math.min(lineCol, columns)) + lines[last].slice(lineCol);
        for (let col = 0; col <= lineCol; col++) lineStyles[last][col] = 0;
      } else {
        lines[last] = lines[last].slice(0, lineCol);
        lineStyles[last].length = lineCol;
      }
    } else if (command === "C") lineCol = Math.min(columns - 1, lineCol + count);
    else if (command === "D") lineCol = Math.max(0, lineCol - count);
    else if (command === "G") lineCol = Math.max(0, Math.min(columns - 1, value - 1));
    else if (command === "H" || command === "f") lineCol = Math.max(0, Math.min(columns - 1, second - 1));
    return;
  }

  switch (command) {
    case "H": case "f": cursorRow = (value || 1) - 1; cursorCol = (second || 1) - 1; break;
    case "d": cursorRow = (value || 1) - 1; break;
    case "G": cursorCol = (value || 1) - 1; break;
    case "A": cursorRow -= count; break;
    case "B": cursorRow += count; break;
    case "C": cursorCol += count; break;
    case "D": cursorCol -= count; break;
    case "s": savedCursorRow = cursorRow; savedCursorCol = cursorCol; break;
    case "u": cursorRow = savedCursorRow; cursorCol = savedCursorCol; break;
    case "X": clearScreenCells(cursorRow, cursorCol, cursorCol + count - 1); break;
    case "K":
      if (value === 2) clearScreenCells(cursorRow, 0, columns - 1);
      else if (value === 1) clearScreenCells(cursorRow, 0, cursorCol);
      else clearScreenCells(cursorRow, cursorCol, columns - 1);
      break;
    case "J":
      if (value === 2 || value === 3) {
        screenRows = blankScreenRows();
      } else if (value === 1) {
        for (let row = 0; row < cursorRow; row++) clearScreenCells(row, 0, columns - 1);
        clearScreenCells(cursorRow, 0, cursorCol);
      } else {
        clearScreenCells(cursorRow, cursorCol, columns - 1);
        for (let row = cursorRow + 1; row < screenHeight; row++) clearScreenCells(row, 0, columns - 1);
      }
      break;
    case "S": scrollScreenUp(count); break;
    case "T":
      for (let i = 0; i < Math.min(count, screenHeight); i++) {
        screenRows.pop(); screenStyles.pop();
        screenRows.unshift(" ".repeat(columns)); screenStyles.unshift(Array(columns).fill(0));
      }
      break;
    case "@": {
      const row = screenRows[cursorRow].split("");
      row.splice(cursorCol, 0, ...Array(Math.min(count, columns - cursorCol)).fill(" "));
      screenRows[cursorRow] = row.slice(0, columns).join("");
      screenStyles[cursorRow].splice(cursorCol, 0, ...Array(Math.min(count, columns - cursorCol)).fill(0));
      screenStyles[cursorRow].length = columns;
      break;
    }
    case "P": {
      const amount = Math.min(count, columns - cursorCol);
      const row = screenRows[cursorRow].split("");
      row.splice(cursorCol, amount);
      screenRows[cursorRow] = row.concat(Array(columns - row.length).fill(" ")).join("");
      screenStyles[cursorRow].splice(cursorCol, amount);
      screenStyles[cursorRow].push(...Array(amount).fill(0));
      break;
    }
    case "L":
      for (let i = 0; i < count && cursorRow < screenHeight; i++) {
        screenRows.splice(cursorRow, 0, " ".repeat(columns));
        screenStyles.splice(cursorRow, 0, Array(columns).fill(0));
        screenRows.pop(); screenStyles.pop();
      }
      break;
    case "M":
      for (let i = 0; i < count && cursorRow < screenHeight; i++) {
        screenRows.splice(cursorRow, 1); screenStyles.splice(cursorRow, 1);
        screenRows.push(" ".repeat(columns)); screenStyles.push(Array(columns).fill(0));
      }
      break;
    default: return;
  }
  cursorRow = Math.max(0, Math.min(screenHeight - 1, cursorRow));
  cursorCol = Math.max(0, Math.min(columns - 1, cursorCol));
}

function advanceScreenRow() {
  if (cursorRow < screenHeight - 1) cursorRow++;
  else scrollScreenUp(1);
}

function putChar(ch) {
  if (screenMode) {
    if (ch === "\r") cursorCol = 0;
    else if (ch === "\n") advanceScreenRow();
    else if (ch === "\b") cursorCol = Math.max(0, cursorCol - 1);
    else if (ch === "\t") cursorCol = Math.min(columns - 1, cursorCol + 8 - cursorCol % 8);
    else if (ch >= " " && ch !== "\x7f") {
      if (cursorCol >= columns) { cursorCol = 0; advanceScreenRow(); }
      const glyph = lineDrawing ? glyphs[ch] ?? ch : ch;
      const row = screenRows[cursorRow];
      screenRows[cursorRow] = row.slice(0, cursorCol) + glyph + row.slice(cursorCol + 1);
      screenStyles[cursorRow][cursorCol] = currentStyle;
      cursorCol++;
    }
    return;
  }
  if (ch === "\r") lineCol = 0;
  else if (ch === "\n") { lines.push(""); lineStyles.push([]); lineCol = 0; }
  else if (ch === "\b" || ch === "\x7f") {
    lineCol = Math.max(0, lineCol - 1);
    setLineCell(lines.length - 1, lineCol, " ", 0);
  } else if (ch === "\t") {
    const target = Math.min(columns, lineCol + 8 - lineCol % 8);
    while (lineCol < target) putChar(" ");
  } else if (ch >= " " && ch !== "\x7f") {
    if (lineCol >= columns) { lines.push(""); lineStyles.push([]); lineCol = 0; }
    setLineCell(lines.length - 1, lineCol++, ch);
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
      escapeState = "";
      if (ch === "[") escapeState = "csi";
      else if (ch === "]") escapeState = "osc";
      else if (ch === "(") escapeState = "charset";
      else if (ch === ")") escapeState = "skip";
      else if (ch === "7") { savedCursorRow = cursorRow; savedCursorCol = screenMode ? cursorCol : lineCol; }
      else if (ch === "8") { cursorRow = savedCursorRow; if (screenMode) cursorCol = savedCursorCol; else lineCol = savedCursorCol; }
      else if (ch === "D") { if (screenMode) advanceScreenRow(); else putChar("\n"); }
      else if (ch === "E") { if (screenMode) { cursorCol = 0; advanceScreenRow(); } else putChar("\n"); }
      else if (ch === "M" && screenMode) {
        if (cursorRow > 0) cursorRow--;
        else { screenRows.pop(); screenStyles.pop(); screenRows.unshift(" ".repeat(columns)); screenStyles.unshift(Array(columns).fill(0)); }
      }
      else if (ch === "c") {
        screenMode = false; cursorRow = cursorCol = lineCol = 0;
        lines = [""]; lineStyles = [[]]; setAnsiStyle("");
      }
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
  if (lines.length > 500) {
    const excess = lines.length - 500;
    lines.splice(0, excess);
    lineStyles.splice(0, excess);
    scroll = Math.max(0, scroll - excess);
  }
}

function brighten(color) {
  const red = Math.min(255, ((color >> 16) & 255) + 40);
  const green = Math.min(255, ((color >> 8) & 255) + 40);
  const blue = Math.min(255, (color & 255) + 40);
  return (red << 16) | (green << 8) | blue;
}

function terminalLine(value, styles) {
  return Drawing({ height: lineHeight }, ({ x, y }) => {
    for (let col = 0; col < columns; col++) {
      const character = value[col] || " ";
      const style = styles?.[col] ?? 0;
      let foreground = styleFg[style] ?? ink;
      let cellBackground = styleBg[style] ?? -1;
      if (styleReverse[style]) {
        const previous = foreground;
        foreground = cellBackground < 0 ? background : cellBackground;
        cellBackground = previous;
      }
      const left = x + col * fontAdvance;
      if (cellBackground >= 0) rect(left, y, fontAdvance, lineHeight, cellBackground);
      if (character !== " ") {
        text(left, y, character, styleBold[style] ? brighten(foreground) : foreground);
        if (styleUnderline[style]) rect(left, y + lineHeight - 3, fontAdvance - 2, 1, foreground);
      }
    }
  });
}

function resizeScreenBuffer(rows) {
  screenHeight = Math.max(1, rows);
  if (screenMode) {
    screenRows.length = Math.min(screenRows.length, screenHeight);
    screenStyles.length = Math.min(screenStyles.length, screenHeight);
    while (screenRows.length < screenHeight) {
      screenRows.push(" ".repeat(columns));
      screenStyles.push(Array(columns).fill(0));
    }
    cursorRow = Math.max(0, Math.min(screenHeight - 1, cursorRow));
  }
  if (running) resize(columns, screenHeight);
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
  else if (action === "delete") write("\x7f");
  else if (action === "tab") write("\t");
  else if (action === "ctrlc") write("\x03");
  else if (action === "escape") write("\x1b");
  else if (action === "up") write(applicationCursorKeys ? "\x1bOA" : "\x1b[A");
  else if (action === "down") write(applicationCursorKeys ? "\x1bOB" : "\x1b[B");
  mode = nextKeyboardMode(mode, action);
}

function draw() {
  const rows = visibleRows();
  const keyboardTop = appHeight - keyboardHeight;
  scroll = Math.min(scroll, Math.max(0, lines.length - rows));
  const end = lines.length - scroll;
  const firstLine = screenMode ? 0 : Math.max(0, end - rows);
  const sourceRows = screenMode ? screenRows : lines;
  const sourceStyles = screenMode ? screenStyles : lineStyles;
  const shown = sourceRows.slice(firstLine, firstLine + rows);
  const areaHeight = rows * lineHeight + 6;
  const cursorDisplayRow = screenMode ? cursorRow : lines.length - 1 - firstLine;
  const cursorDisplayCol = screenMode ? cursorCol : lineCol;
  const showCursor = cursorVisible && blink && (screenMode || scroll === 0) && cursorDisplayRow >= 0 && cursorDisplayRow < shown.length;

  Container({ backgroundColor: background }, [
    Card({ margin: { horizontal: margin, top: 4 }, height: areaHeight, fill: background }, [
      Column(
        { padding: { horizontal: 4, top: 3 } },
        shown.map((line, index) => terminalLine(line.slice(0, columns), sourceStyles[firstLine + index])),
      ),
    ]),
    notice && Text(notice, { margin: { top: areaHeight + 6 }, align: "center", color: 0xf0b0a0 }),
    Row({ margin: { horizontal: margin, top: areaHeight + 10 }, height: toolbarHeight, gap: 6 }, [
      toolbarKey("TAB", "tab"),
      toolbarKey("^C", "ctrlc"),
      toolbarKey("ESC", "escape"),
      toolbarKey("UP", "up"),
      toolbarKey("DN", "down"),
      toolbarKey(keyboard ? "HIDE" : "KEYS", "keys"),
    ]),
    running && showCursor &&
      Card({
        x: margin + 4 + Math.min(cursorDisplayCol, columns - 1) * fontAdvance,
        y: 7 + cursorDisplayRow * lineHeight,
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
    if ((screenMode || scroll === 0) && cursorVisible && now - blinkTime >= 500) {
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
    draw();
  } else if (phase === 1 && !screenMode && !action && gesture) {
    const delta = Math.round((y - gesture.y) / lineHeight);
    scroll = Math.max(0, Math.min(Math.max(0, lines.length - visibleRows()), gesture.scroll + delta));
    draw();
  } else if (phase === 1 && gesture && action !== pressed) {
    pressed = action;
    draw();
  } else if (phase === 2 && gesture) {
    pressed = "";
    const released = gesture.action;
    gesture = null;
    if (released && released === action) {
      if (released === "keys") {
        keyboard = !keyboard;
        resizeScreenBuffer(visibleRows());
      } else sendKey(released);
    }
    draw();
  } else if (phase === 3) {
    pressed = "";
    gesture = null;
    draw();
  }
}

draw();
