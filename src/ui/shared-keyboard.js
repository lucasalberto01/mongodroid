const keyboardRowHeight = 64;
const keyboardRowCount = 5;
const keyboardHeight = keyboardRowHeight * keyboardRowCount + 12;

function SoftKeyboard({ y, mode, pressed, submit = ["key:\n", "ENTER"], numeric = false }) {
  const symbols = mode === 2;
  const chars = row => [...(mode === 1 ? row.toUpperCase() : row)].map(char => [`key:${char}`, char, 1]);
  const rows = [chars("1234567890")];
  if (numeric) {
    rows.push([["clearTime", "CLEAR", 2.5], ["delete", "DEL", 2.5], [...submit, 3]]);
  } else {
    rows.push(
      chars(symbols ? "!@#*-_+?.%" : "qwertyuiop"),
      chars(symbols ? ":/\\=\",;'`" : "asdfghjkl"),
      [
        ...(symbols ? chars("[]{}<>|&$^~()") : [["shift", "CAPS", 1.15], ...chars("zxcvbnm")]),
        ["delete", "DEL", 2.15],
      ],
      [["keyboard", symbols ? "ABC" : "?123", 1.8], ["key: ", "SPACE", 5.8], [...submit, 2.7]],
    );
  }

  return Layer({ y, height: keyboardHeight, fill: 0xe0e7f0, block: true }, [
    Layer({ height: 2, fill: 0xabb9cb }),
    Column({
      alignItems: "center",
      margin: { top: 6 + (keyboardRowCount - rows.length) * keyboardRowHeight },
      gap: 8,
    }, rows.map((row, index) => {
      const units = row.reduce((sum, [, , weight]) => sum + weight, 0);
      return Row({ width: Math.round((W - 16) * Math.min(1, units / 10.3)), height: keyboardRowHeight - 8 },
        row.map(([action, label, flex]) => {
          const primary = action === submit[0];
          const active = pressed === action || (action === "shift" && mode === 1);
          const control = !action.startsWith("key:");
          const fill = active ? 0x324d73 : primary ? 0x426082 : control ? 0xc3d5f3 : index === 0 ? 0xf1f5fb : white;
          const inset = index === 0 ? 6 : 0;
          return Layer({ flex, action, margin: { horizontal: 3 } }, [
            Layer({ margin: { horizontal: 2, top: inset + 2 }, radius: 8, fill: 0xb1c0d2 }),
            Layer({ margin: { horizontal: 2, top: inset, bottom: 2 }, radius: 8, fill }),
            Row({ padding: { top: inset }, alignItems: "center" }, [
              Text(label, { align: "center", color: active || primary ? white : ink }),
            ]),
          ]);
        }));
    })),
  ]);
}

function nextKeyboardMode(mode, action) {
  if (action === "keyboard") return mode === 2 ? 0 : 2;
  if (action === "shift" && mode !== 2) return mode === 0 ? 1 : 0;
  if (mode === 1 && action.startsWith("key:")) return 0;
  return mode;
}
