import { state } from './state.js';

// Seven-segment display renderer
export function seg7Digit(ch, x, y, s, color) {
  const w = 5 * s, h = 9 * s, t = Math.max(2, Math.round(s * 0.4)), half = Math.floor(h / 2);
  const sets = { 0: "abcdef", 1: "bc", 2: "abged", 3: "abgcd", 4: "fgbc", 5: "afgcd",
    6: "afgedc", 7: "abc", 8: "abcdefg", 9: "abcdfg", "-": "g" };
  const on = sets[ch] || "";
  if (on.includes("a")) rect(x + t, y, w - t * 2, t, color);
  if (on.includes("b")) rect(x + w - t, y + t, t, half - t, color);
  if (on.includes("c")) rect(x + w - t, y + half, t, half - t, color);
  if (on.includes("d")) rect(x + t, y + h - t, w - t * 2, t, color);
  if (on.includes("e")) rect(x, y + half, t, half - t, color);
  if (on.includes("f")) rect(x, y + t, t, half - t, color);
  if (on.includes("g")) rect(x + t, y + half - Math.floor(t / 2), w - t * 2, t, color);
}

export function seg7Measure(text, s) {
  let units = 0;
  for (const ch of text) units += ch === "." ? 3 : 6;
  return Math.max(0, units * s - s);
}

export function seg7Draw(text, right, y, s, color) {
  let x = right - seg7Measure(text, s);
  for (const ch of text) {
    if (ch === ".") {
      const dot = Math.max(3, Math.round(s * 0.6));
      rect(x, y + 9 * s - dot, dot, dot, color);
      x += 3 * s;
    } else {
      seg7Digit(ch, x, y, s, color);
      x += 6 * s;
    }
  }
}
