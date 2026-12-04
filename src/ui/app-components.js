// Adapter for the component renderer in a packaged app's QuickJS context.
const W = appWidth;
const displayHeight = appHeight;
const fieldAdvance = fontAdvance;
const glyphHeight = fontHeight;
const fieldInset = 16;
const ink = 0x182336;
const white = 0xffffff;
const paper = 0xf4f4f0;
const launcherAccent = 0xc3d5f3;
const keyText = globalThis.text;
let caret;

function text(y, label, color) {
  keyText(Math.max(0, Math.floor((W - [...label].length * fieldAdvance) / 2)), y, label, color);
}

export { Container, Row, Column, Card, Text, Button, Input, Select, Drawing, hit, componentPress };
export { SoftKeyboard, keyboardHeight, nextKeyboardMode };
