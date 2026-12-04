// Mongodroid Calculator App
// The launcher handles Home and Back. Event 4 is an idle tick.
import { Container, Column, Row, Card, Text, Button, hit } from "hello:ui";

const W = appWidth;
const contentTop = appTop;
const white = 0xffffff;
const bg = 0xf0f0f0;

// Calculator state
let display = "0";
let prevValue = null;
let operator = null;
let waitingForOperand = false;
let error = false;

// Colors
const displayBg = 0x182336;
const displayFg = 0xc3d5f3;
const btnDigit = 0xfdfdf7;
const btnOp = 0xb4d3ff;
const btnClear = 0xffdf96;
const btnEq = 0x426082;
const btnText = 0x111111;

// Layout
const margin = 48;
const displayHeight = 172;
const btnGap = 14;
const btnCols = 4;
const btnHeight = 140;
const btnTop = 400;

// Button definitions
const buttons = [
  ["C", "clear", btnClear], ["DEL", "del", btnClear], ["+/-", "neg", btnClear], ["/", "div", btnOp],
  ["7", "7", btnDigit], ["8", "8", btnDigit], ["9", "9", btnDigit], ["*", "mul", btnOp],
  ["4", "4", btnDigit], ["5", "5", btnDigit], ["6", "6", btnDigit], ["-", "sub", btnOp],
  ["1", "1", btnDigit], ["2", "2", btnDigit], ["3", "3", btnDigit], ["+", "add", btnOp],
  ["0", "0", btnDigit, 2], [".", "dot", btnDigit], ["=", "eq", btnEq],
];

function inputDigit(digit) {
  if (error) reset();
  if (waitingForOperand) {
    display = digit;
    waitingForOperand = false;
  } else {
    if (display.length >= 12) return;
    display = display === "0" ? digit : display + digit;
  }
}

function inputDot() {
  if (error) reset();
  if (waitingForOperand) {
    display = "0.";
    waitingForOperand = false;
    return;
  }
  if (!display.includes(".")) display += ".";
}

function reset() {
  display = "0";
  prevValue = null;
  operator = null;
  waitingForOperand = false;
  error = false;
}

function del() {
  if (error) return reset();
  if (waitingForOperand) return;
  display = display.slice(0, -1);
  if (!display || display === "-") display = "0";
}

function neg() {
  if (error || display === "0") return;
  display = display.startsWith("-") ? display.slice(1) : "-" + display;
}

function compute(a, op, b) {
  switch (op) {
    case "add": return a + b;
    case "sub": return a - b;
    case "mul": return a * b;
    case "div": return b === 0 ? NaN : a / b;
  }
  return b;
}

function formatResult(v) {
  if (!Number.isFinite(v)) return "ERR";
  return String(Math.round(v * 1e9) / 1e9);
}

function performOperation(nextOperator) {
  const inputValue = parseFloat(display);
  
  if (prevValue == null) {
    prevValue = inputValue;
  } else if (operator && !waitingForOperand) {
    const result = compute(prevValue, operator, inputValue);
    display = formatResult(result);
    if (display === "ERR") {
      error = true;
      prevValue = null;
      operator = null;
      return;
    }
    prevValue = parseFloat(display);
  }
  
  waitingForOperand = true;
  operator = nextOperator;
}

function equals() {
  const inputValue = parseFloat(display);
  if (operator && prevValue != null) {
    const result = compute(prevValue, operator, inputValue);
    display = formatResult(result);
    if (display === "ERR") {
      error = true;
    }
    prevValue = null;
    operator = null;
    waitingForOperand = true;
  }
}

function handleKey(key) {
  if (error && key !== "clear") reset();
  
  switch (key) {
    case "clear": reset(); break;
    case "del": del(); break;
    case "neg": neg(); break;
    case "dot": inputDot(); break;
    case "eq": equals(); break;
    case "add": case "sub": case "mul": case "div":
      performOperation(key); break;
    default:
      if (key >= "0" && key <= "9") inputDigit(key);
  }
}

function draw() {
  const rows = [];
  let keys = [], columns = 0;
  for (const [label, action, fill, span = 1] of buttons) {
    keys.push(Button(label, { action, flex: span,
      // A wide key also occupies the gap between the cells it spans.
      width: btnGap * (span - 1),
      height: btnHeight, fill, border: 3, borderColor: btnText, color: fill === btnEq ? white : btnText }));
    columns += span;
    if (columns === btnCols) {
      rows.push(Row({ height: btnHeight, gap: btnGap }, keys));
      keys = [];
      columns = 0;
    }
  }
  Container({ backgroundColor: bg }, [
    Card({ margin: { top: 180 - contentTop, horizontal: margin }, height: displayHeight, fill: displayBg }, [
      Text(operator ? `${prevValue} ${getOpSymbol(operator)}` : "", { x: 20, y: 80, color: displayFg }),
      Text(display, { x: 20, y: 120, color: displayFg }),
    ]),
    Column({ margin: { top: btnTop - contentTop, horizontal: margin }, gap: btnGap }, rows),
  ]);
}

function getOpSymbol(op) {
  switch (op) {
    case "add": return "+";
    case "sub": return "-";
    case "mul": return "*";
    case "div": return "/";
  }
  return "";
}

let pressedKey = null;
export function onTouch(phase, x, y) {
  if (phase === 0) pressedKey = hit(x, y);
  else if (phase === 3) pressedKey = null;
  else if (phase === 2) {
    const key = pressedKey;
    pressedKey = null;
    if (key && key === hit(x, y)) {
      handleKey(key);
      draw();
    }
  }
}

// Initial draw
draw();
