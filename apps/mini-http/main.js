import { fetch } from "hello:http";
import { Container, Column, Card, Text, Button, Input, Select, hit, SoftKeyboard, keyboardHeight, nextKeyboardMode } from "hello:ui";

const methods = ["GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"];
const tabs = ["URL", "HEADERS", "BODY", "RESPONSE"];
const limits = [1024, 4096, 8192];
const fields = ["https://example.com", "", ""];
const ink = 0x182336, white = 0xffffff, blue = 0xc3d5f3, paper = 0xf4f4f0;
const margin = 36, width = appWidth - 2 * margin;
const contentTop = typeof appTop === "number" ? appTop : 60;
const columns = Math.floor((width - 32) / fontAdvance);
const keyboardTop = appHeight - keyboardHeight;
const previewTop = 336, lineHeight = 26;
let method = 0, tab = 0, editing = false, layout = 0, pending = false, responseChanged = false;
let status = "Ready", response = "", offset = 0, gesture = null;

function button(x, y, w, h, label, action, selected = false) {
  return { x, y, w, h, label, action, selected };
}

function controls() {
  const buttons = [
    button(margin, 112, 180, 72, methods[method] + " >", "method", true),
    button(appWidth - margin - 180, 112, 180, 72, pending ? "WAIT" : "SEND", "send", true),
  ];
  if (tab === 3) return buttons;
  buttons.push(button(appWidth - margin - 136, 284, 136, 44, editing ? "DONE" : "EDIT", "edit", true));
  if (!editing) return buttons;
  buttons.push(button(margin, 284, 126, 44, "CLEAR", "clear"));
  return buttons;
}

function preview() {
  const value = tab === 3 ? response : fields[tab];
  const lines = value.replace(/\r/g, "").split("\n").flatMap(line => {
    const rows = [];
    for (let i = 0; i < line.length; i += columns) rows.push(line.slice(i, i + columns));
    return rows.length ? rows : [""];
  });
  const bottom = editing ? keyboardTop - 12 : appHeight - 30;
  return { lines, bottom, visible: Math.floor((bottom - previewTop - 22) / lineHeight) };
}

function draw(pressed) {
  const { lines, bottom, visible } = preview();
  const max = Math.max(0, lines.length - visible);
  offset = Math.min(offset, max);
  const hints = ["Enter an HTTP or HTTPS URL", "One header per line: Name: Value",
    "Optional raw body (JSON or text)", "Send a request to see the response"];
  const content = (tab === 3 ? response : fields[tab]) ? lines.slice(offset, offset + visible) : [hints[tab]];
  const track = bottom - previewTop - 12;
  const thumb = Math.max(16, Math.floor(track * visible / lines.length));
  Container({ backgroundColor: paper }, [
    Text(status, { x: margin, y: 86 - contentTop, color: ink }),
    Select(tabs.map((label, i) => ({
      value: i, label, action: `tab:${i}`, layout: { flex: 1, height: 64, border: 2 },
    })), { margin: { horizontal: margin, top: 208 - contentTop }, height: 64, gap: 5,
      value: tab, optionFill: white }),
    Input("", { x: margin, y: previewTop - contentTop, width, height: bottom - previewTop,
      action: "preview", border: 0 }, [
      Column({ padding: { horizontal: 12, top: 14 } }, content.map(line =>
        Text(line.replace(/[^\x20-\x7e]/g, "?"), { height: lineHeight, color: ink }))),
      max > 0 && Card({ x: width - 7, y: 6 + Math.round((track - thumb) * offset / max),
        width: 4, height: thumb, fill: 0x426082 }),
    ]),
    ...controls().map(({ x, y, w, h, label, action, selected }) => Button(label, {
      x, y: y - contentTop, width: w, height: h, action, border: 2,
      fill: selected ? blue : white, color: ink,
    })),
    editing && SoftKeyboard({ y: keyboardTop - contentTop, mode: layout, pressed,
      submit: tab === 0 ? ["edit", "DONE"] : undefined }),
  ]);
}

async function send() {
  if (pending) return;
  const url = fields[0].trim();
  const headers = fields[1].split("\n").map(line => line.trim()).filter(Boolean);
  const verb = methods[method];
  const body = fields[2] || undefined;
  if (!/^https?:\/\/[^/\s]+/i.test(url)) status = "Enter an HTTP or HTTPS URL";
  else if (headers.length > 20 || headers.some(line => !/^[A-Za-z0-9-]+:/.test(line)))
    status = "Use up to 20 headers: Name: Value";
  else if ((verb === "GET" || verb === "HEAD") && body) status = `${verb} does not accept a body`;
  else {
    status = "Sending...";
    response = "";
    pending = true;
    tab = 3;
    editing = false;
    offset = 0;
    try {
      const result = await fetch(url, {
        method: verb,
        headers: headers.map(line => {
          const colon = line.indexOf(":");
          return [line.slice(0, colon), line.slice(colon + 1)];
        }),
        body,
      });
      const heading = `HTTP ${result.status}\n` +
        [...result.headers].map(([name, value]) => `${name}: ${value}`).join("\n") + "\n\n";
      const text = heading + await result.text();
      response = text.slice(0, 4096);
      status = `HTTP ${result.status}` + (text.length > 4096 ? " - Preview truncated" : "");
    } catch (error) {
      status = "Request failed";
      response = error.message;
    } finally {
      pending = false;
      responseChanged = true;
    }
  }
}

function activate(action) {
  if (action === "send") send();
  else if (action === "method") method = (method + 1) % methods.length;
  else if (action.startsWith("tab:")) {
    tab = Number(action.slice(4));
    editing = false;
    offset = 0;
  } else if (action === "edit") editing = !editing;
  else if (action === "keyboard" || action === "shift") layout = nextKeyboardMode(layout, action);
  else if (action === "clear") fields[tab] = "";
  else if (action === "delete") fields[tab] = fields[tab].slice(0, -1);
  else if (action.startsWith("key:") && fields[tab].length < limits[tab]) {
    const key = action.slice(4);
    if (tab !== 0 || !/\s/.test(key)) {
      fields[tab] += key;
      layout = nextKeyboardMode(layout, action);
    }
  }
  if (editing) {
    const { lines, visible } = preview();
    offset = Math.max(0, lines.length - visible);
  }
}

export function onTouch(phase, x, y) {
  if (phase === 9 && editing) {
    editing = false;
    gesture = null;
    draw();
    return true;
  }
  if (phase === 4) {
    if (responseChanged) {
      responseChanged = false;
      draw();
    }
    return;
  }
  const target = () => hit(x, y);
  if (phase === 0) {
    const action = target();
    gesture = { action, y, offset, scroll: action === "preview" };
    if (action && y >= keyboardTop) draw(action);
  } else if (phase === 3) {
    gesture = null;
    draw();
  }
  else if (gesture && gesture.scroll && (phase === 1 || phase === 2)) {
    const next = Math.max(0, gesture.offset + Math.round((gesture.y - y) / lineHeight));
    if (next !== offset) { offset = next; draw(); }
    if (phase === 2) gesture = null;
  } else if (gesture && phase === 2) {
    const action = gesture.action;
    gesture = null;
    if (action && action === target()) activate(action);
    draw();
  }
}

draw();
