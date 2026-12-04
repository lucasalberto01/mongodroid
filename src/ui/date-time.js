function DateTimeScreen() {
  const current = new Date().toISOString();
  shownClockState = typeof clockState === "function" ? clockState() : -1;
  const states = [
    "NTP WAITING FOR WIFI",
    "NTP SYNCING",
    "NTP SYNCHRONIZED",
    "NTP FAILED",
    "CLOCK SET MANUALLY",
  ];
  const padded = dateInput.padEnd(12, "_");
  const fields = [padded.slice(0, 4), padded.slice(4, 6),
    padded.slice(6, 8), padded.slice(8, 10), padded.slice(10)];
  return Layer({}, [
    Text(`${current.slice(0, 10)} ${current.slice(11, 16)} UTC`, { y: 310, align: "center" }),
    Text(dateNotice || states[shownClockState] || "BOOT UPDATE REQUIRED", { y: 370, align: "center" }),
    keyboardOpen && Text("YYYY MM DD HH MM UTC", { y: keyboardTop - 74, align: "center" }),
    keyboardOpen && Text(fields.join(" "), { y: keyboardTop - 32, align: "center" }),
  ]);
}

function applyDateTime() {
  const year = Number(dateInput.slice(0, 4));
  const month = Number(dateInput.slice(4, 6));
  const day = Number(dateInput.slice(6, 8));
  const hour = Number(dateInput.slice(8, 10));
  const minute = Number(dateInput.slice(10));
  const value = new Date(Date.UTC(year, month - 1, day, hour, minute));
  if (
    dateInput.length !== 12 ||
    year < 2000 ||
    year > 2037 ||
    value.getUTCFullYear() !== year ||
    value.getUTCMonth() !== month - 1 ||
    value.getUTCDate() !== day ||
    value.getUTCHours() !== hour ||
    value.getUTCMinutes() !== minute
  ) {
    dateNotice = "INVALID DATE OR TIME";
  } else if (typeof setClock !== "function") {
    dateNotice = "BOOT UPDATE REQUIRED";
  } else if (setClock(value.getTime() / 1000)) {
    dateNotice = "";
    keyboardOpen = false;
    updateTelemetry(monotonicMs());
  } else {
    dateNotice = "CANNOT SET CLOCK";
  }
}
