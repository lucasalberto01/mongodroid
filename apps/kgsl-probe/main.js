import { Container, Column, Text } from "hello:ui";
import { drawFrame, spawnNative, stepNative } from "hello:process";

const frameWidth = 256;
const frameHeight = 263;
const metaRows = 7;
const metaBytes = frameWidth * metaRows * 4;
const circleBytes = frameWidth * frameWidth * 4;
const frameBytes = frameWidth * frameHeight * 4;
const helper = spawnNative("kgsl-probe-arm32", frameWidth, frameHeight);
let result = null;
let circle = null;
let error = "";

function hex(value) {
  return `0x${(value >>> 0).toString(16).padStart(8, "0")}`;
}

function draw() {
  const lines = result
    ? result.deviceStatus === 3 && result.drawError === 0 && result.pixelCount > 0
      ? [
          "KGSL GPU DRAW OK",
          `ADRENO 505  CHIP ${hex(result.chip)}`,
          `CYAN RING: ${result.pixelCount} GPU-WRITTEN PIXELS`,
        ]
      : result.deviceStatus !== 3
        ? [
            "KGSL QUERY FAILED",
            `ERRNO ${result.deviceError}`,
            "GPU DID NOT ACCEPT THE TEST",
          ]
        : [
            "KGSL QUERY OK",
            `CIRCLE FAILED: ERRNO ${result.drawError}`,
            `GPU-WRITTEN PIXELS: ${result.pixelCount}`,
          ]
    : [error || (helper ? "INITIALIZING ADRENO 505..." : "COULD NOT START KGSL HELPER")];

  Container({ backgroundColor: 0x182336 }, [
    Column({ margin: { horizontal: 24, top: 150 }, gap: 18, alignItems: "center" },
      lines.map(line => Text(line, { align: "center", color: 0xffffff }))),
  ]);

  // drawFrame composites the GPU-produced RGBA buffer into the app window.
  if (circle) drawFrame(circle, frameWidth, frameWidth, 232, 320, frameWidth, frameWidth);
}

export function onTouch(phase) {
  if (phase !== 4 || !helper || result) return false;
  try {
    const frame = stepNative(0);
    // stepNative returns null while a helper request is still in flight.
    if (frame && frame.byteLength === frameBytes) {
      const words = new Uint32Array(frame);
      result = {
        deviceStatus: words[0],
        deviceError: words[1],
        chip: words[3],
        drawError: words[7],
        pixelCount: words[8],
      };
      if (result.deviceStatus === 3 && result.drawError === 0 &&
          result.pixelCount > 0 && frame.byteLength === metaBytes + circleBytes)
        circle = frame.slice(metaBytes);
      draw();
    }
  } catch (failure) {
    error = String(failure.message || failure);
    draw();
  }
  return true;
}

draw();
