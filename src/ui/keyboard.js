function passwordField() {
  const y = 270;
  const width = W - fieldLeft * 2;
  const visible = Math.floor((width - fieldInset * 2) / fieldAdvance) - 1;
  const start = Math.max(0, cursor - visible, Math.min(cursor, password.length - visible));
  return { y, width, start, value: password.slice(start, start + visible) };
}

function PasswordScreen() {
  const field = passwordField();
  const { y, width, start, value } = field;
  return Layer({}, [
    Text(networkLabel(selectedNetwork), { y: y - 96, align: "center" }),
    Text("ENTER THE NETWORK PASSWORD", { y: y - 56, align: "center" }),
    Input(showPassword ? value : "*".repeat(value.length), {
      x: fieldLeft,
      y,
      width,
      height: 72,
      action: "input",
      focused: keyboardOpen,
      cursor: cursor - start,
      placeholder: keyboardOpen ? "" : "Tap to enter password",
    }),
    Layer({ x: fieldLeft, y: y + 76, width: 120, height: 56, action: "show" }, [Text(showPassword ? "HIDE" : "SHOW", { x: 8, y: 18 })]),
    !keyboardOpen && Layer({ x: W - fieldLeft - 150, y: y + 76, width: 150, height: 56, action: "connect" }, [Text("CONNECT", { x: 16, y: 18 })]),
    connectionMessage && Text(connectionMessage, { y: y + 145, align: "center" }),
  ]);
}

function Keyboard() {
  const options = { y: keyboardTop, mode: keyboardMode, pressed };
  if (screen === "dateTime") return SoftKeyboard({ ...options, numeric: true, submit: ["applyTime", "SET UTC"] });
  if (screen === "files") {
    return SoftKeyboard({ ...options, submit: fileMode === "editor" ? undefined : ["file:apply", "APPLY"] });
  }
  return SoftKeyboard({ ...options, submit: ["connect", "CONNECT"] });
}
