import { Container, Column, Row, Card, Text, Button, Input, hit, SoftKeyboard, keyboardHeight, nextKeyboardMode } from "hello:ui";

const ink = 0x182336, paper = 0xf4f4f0, blue = 0xc3d5f3;
const left = 36, inset = 16, top = 148, rowHeight = 26;
const width = appWidth - 2 * left;
const contentTop = appTop;
const columns = Math.floor((width - inset * 2) / fontAdvance) - 1;
const keyboardTop = appHeight - keyboardHeight;
let content = [...noteStorage()];
let cursor = content.length;
let editing = false, layout = 0, offset = 0, gesture = null, notice = "";

function editor() {
  const rows = [];
  let start = 0;
  for (let i = 0; i < content.length; i++) {
    if (content[i] === "\n") {
      rows.push({ start, end: i });
      start = i + 1;
    } else if (i - start === columns) {
      rows.push({ start, end: i });
      start = i;
    }
  }
  rows.push({ start, end: content.length });
  const bottom = editing ? keyboardTop - 12 : appHeight - 24;
  const visible = Math.max(1, Math.floor((bottom - top - 2 * inset) / rowHeight));
  return { rows, bottom, visible, max: Math.max(0, rows.length - visible) };
}

function revealCursor() {
  const { rows, visible } = editor();
  const row = rows.findLastIndex(item => item.start <= cursor);
  offset = Math.max(row - visible + 1, Math.min(offset, row));
}

function draw(pressed) {
  const { rows, bottom, visible, max } = editor();
  offset = Math.min(offset, max);
  const cursorRow = editing ? rows.findLastIndex(row => row.start <= cursor) : -1;
  const track = bottom - top - 12;
  const thumb = Math.max(16, Math.floor(track * visible / rows.length));
  Container({ backgroundColor: paper }, [
    Row({ margin: { horizontal: left, top: 92 - contentTop }, height: 54, alignItems: "center" }, [
      Button("SAVE", { width: 122, height: 54, action: "save", border: 2, color: ink, fill: blue }),
      Text(notice, { flex: 1, margin: { horizontal: 24 }, color: ink }),
      Button(editing ? "DONE" : "EDIT", { width: 122, height: 54, action: "edit", border: 2, color: ink }),
    ]),
    Input("", { x: left, y: top - contentTop, width, height: bottom - top, border: 2, action: "editor" }, [
      Column({ padding: { horizontal: inset, top: inset } },
        rows.slice(offset, offset + visible).map(({ start, end }) =>
          Text(content.slice(start, end).join("").replace(/[^\x20-\x7e]/gu, "?"), { height: rowHeight, color: ink }))),
      cursorRow >= offset && cursorRow < offset + visible && Card({
        x: inset + (cursor - rows[cursorRow].start) * fontAdvance - 2,
        y: inset + (cursorRow - offset) * rowHeight - 2, width: 2, height: 19, fill: ink,
      }),
      !content.length && !editing && Text("Tap to write a note", { x: inset, y: inset, color: ink }),
      max > 0 && Card({ x: width - 7, y: 6 + Math.round((track - thumb) * offset / max),
        width: 4, height: thumb, fill: 0x426082 }),
    ]),
    editing && SoftKeyboard({ y: keyboardTop - contentTop, mode: layout, pressed }),
  ]);
}

function activate(action) {
  if (action === "save") notice = noteStorage(content.join("")) ? "SAVED" : "SAVE FAILED";
  else if (action === "edit") {
    editing = !editing;
    if (editing) revealCursor();
  } else if (action === "keyboard" || action === "shift") layout = nextKeyboardMode(layout, action);
  else if (action === "delete" && cursor > 0) {
    content.splice(--cursor, 1);
    notice = "";
    revealCursor();
  } else if (action.startsWith("key:")) {
    const bytes = encodeURIComponent(content.join("")).replace(/%[0-9A-F]{2}/g, "_").length;
    if (bytes >= 2048) {
      notice = "NOTE FULL";
      return;
    }
    content.splice(cursor++, 0, action.slice(4));
    layout = nextKeyboardMode(layout, action);
    notice = "";
    revealCursor();
  }
}

export function onTouch(phase, x, y) {
  const target = () => hit(x, y);
  if (phase === 9 && editing) {
    editing = false;
    gesture = null;
    draw();
    return true;
  }
  if (phase === 0) {
    const action = target();
    gesture = { action, x, y, offset, inEditor: action === "editor", drag: false };
    if (action && y >= keyboardTop) draw(action);
  } else if (phase === 3) {
    gesture = null;
    draw();
  }
  else if (gesture && (phase === 1 || phase === 2)) {
    if (gesture.inEditor && (gesture.drag || Math.abs(y - gesture.y) >= 12)) {
      gesture.drag = true;
      const { max } = editor();
      const next = Math.max(0, Math.min(max, gesture.offset + Math.round((gesture.y - y) / rowHeight)));
      if (next !== offset) { offset = next; draw(); }
    } else if (phase === 2) {
      if (!gesture.inEditor && gesture.action && gesture.action === target()) activate(gesture.action);
      else if (gesture.inEditor && target() === "editor" && Math.abs(x - gesture.x) < 20) {
        const { rows } = editor();
        const index = offset + Math.max(0, Math.floor((y - top - inset) / rowHeight));
        const row = rows[Math.min(rows.length - 1, index)];
        const column = Math.max(0, Math.round((x - left - inset) / fontAdvance));
        cursor = Math.min(row.end, row.start + column);
        editing = true;
        revealCursor();
      }
      draw();
    }
    if (phase === 2) gesture = null;
  }
}

draw();
