import { Container, Column, Row, Card, Button, Text, Drawing, hit } from "hello:ui";
import { spawnNative, stepNative, drawFrame } from "hello:process";

const width = 320, height = 200;
const gameHeight = Math.floor(appWidth * 3 / 4);
const keys = ["LEFT", "RIGHT", "UP", "DOWN", "FIRE", "USE", "MENU", "OK"];
let running = spawnNative("doom-arm32", width, height);
let frame, held = "", tapped = 0;
let status = running ? "STARTING DOOM..." : "COULD NOT START DOOM WORKER";
let viewport;

const keySize = Math.min(104, Math.floor((appWidth - 60) / 6));
const keyGap = 6;
const labels = { UP: "^", DOWN: "v", LEFT: "<", RIGHT: ">" };

function control(action, props = {}) {
  return Button(labels[action] ?? action, {
    action, flex: 1, border: 2, borderColor: 0x101827, color: 0xffffff,
    fill: held === action ? 0xb14d30 : action === "FIRE" ? 0x96382d : 0x405779,
    ...props,
  });
}

function controls() {
  const padWidth = keySize * 3 + keyGap * 2;
  const padHeight = padWidth;
  return Row({ height: padHeight, gap: 18 }, [
    Column({ width: padWidth, gap: keyGap }, [
      Row({ height: keySize, gap: keyGap }, [Card({ flex: 1, fill: null }), control("UP"), Card({ flex: 1, fill: null })]),
      Row({ height: keySize, gap: keyGap }, [control("LEFT"), Card({ flex: 1, fill: 0x26354c }), control("RIGHT")]),
      Row({ height: keySize, gap: keyGap }, [Card({ flex: 1, fill: null }), control("DOWN"), Card({ flex: 1, fill: null })]),
    ]),
    Column({ flex: 1, gap: keyGap }, [
      control("FIRE"),
      control("USE"),
      Row({ height: keySize, gap: keyGap }, [control("MENU"), control("OK")]),
    ]),
  ]);
}

function draw(full = true) {
  Container(full ? { backgroundColor: 0x182336 } : {}, [
    Column({ gap: 10 }, [
      Drawing({ height: gameHeight }, ({ x, y, width: w, height: h }) => {
        viewport = [x, y, w, h];
      }),
      status && Text(status, { color: 0xffffff, align: "center" }),
      Card({ margin: { horizontal: 12 }, padding: 10, height: keySize * 3 + keyGap * 2 + 20,
        fill: 0x182336 }, [controls()]),
    ]),
  ]);
  if (full) paintGame();
}

function paintGame() {
  if (frame && viewport) drawFrame(frame, width, height, ...viewport);
}

export function onTouch(phase, x, y) {
  if (phase === 4 && running) {
    try {
      const index = keys.indexOf(held);
      const result = stepNative(tapped | (index < 0 ? 0 : 1 << index));
      if (result === undefined) return;
      tapped = 0;
      if (result === false) {
        running = false;
        status = "DOOM WORKER STOPPED";
      } else if (result) {
        frame = result;
        const firstFrame = status !== "";
        status = "";
        if (!firstFrame) {
          paintGame();
          return;
        }
      }
      if (result === false || result) draw();
      return;
    } catch (error) {
      running = false;
      frame = null;
      status = String(error.message || error);
    }
    draw();
  } else if (phase === 0 || phase === 1) {
    let target = hit(x, y);
    if (phase === 1 && target !== held && (keys.indexOf(held) >= 4 || keys.indexOf(target) >= 4))
      target = "";
    if (target === held) return;
    held = target;
    const index = keys.indexOf(held);
    // A direção só vale enquanto o dedo está pressionando o botão.
    if (index >= 4) tapped |= 1 << index;
    draw(false);
  } else if (phase === 2 || phase === 3) {
    const wasHeld = held;
    held = "";
    if (phase === 3) tapped = 0;
    if (wasHeld) draw(false);
  }
}

draw();
