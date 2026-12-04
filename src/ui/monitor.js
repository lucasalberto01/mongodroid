const monitorRows = 15;
const monitorColors = {
  cpu: 0x426082,
  ram: 0x337556,
  anon: 0x695395,
  cache: 0x956019,
  kernel: 0x98465b,
  free: 0x466778,
};
const monitorTabs = [
  ["monitorSummary", "SUMMARY"],
  ["monitorProcesses", "PROCESSES"],
];
const monitorControls = [["monitorSort", "SORT"]];

function sampleMonitor(now, force = false) {
  if (
    typeof monitorSnapshot !== "function" ||
    (!force && now - monitorAt < 1000)
  )
    return false;
  monitorPrevious = monitorSample;
  monitorPreviousAt = monitorAt;
  monitorSample = monitorSnapshot(monitorTab === "processes");
  monitorAt = now;
  const load = cpuLoad(monitorSample.cpu, monitorPrevious?.cpu);
  if (load !== null) {
    monitorHistory.push(load);
    if (monitorHistory.length > 40) monitorHistory.shift();
  }
  return true;
}

function cpuLoad(current, previous) {
  if (!current || !previous || current.total <= previous.total) return null;
  return Math.min(
    100,
    Math.max(
      0,
      Math.round(
        100 *
          (1 -
            (current.idle - previous.idle) / (current.total - previous.total)),
      ),
    ),
  );
}

function MonitorButtons(row, y) {
  const selected = monitorTab === "summary" ? "monitorSummary" : "monitorProcesses";
  const options = row.map(([action, label]) => ({
    value: action, action, label, layout: { flex: 1, height: 58 },
  }));
  return Select(options, { margin: { horizontal: fieldLeft, top: y }, height: 58,
    gap: spacing.monitor.controlGap, value: selected });
}

function MonitorBar(x, y, width, height, percent, color = monitorColors.cpu) {
  const fill = Math.round(width * Math.min(100, Math.max(0, percent ?? 0)) / 100);
  return Layer({ x, y, width, height, fill: paper }, [
    fill > 0 && Layer({ width: fill, fill: color }),
  ]);
}

function MonitorSummary() {
  const children = [];
  const {
    cpu,
    cores,
    configured,
    MemTotal,
    MemAvailable,
    MemFree,
    AnonPages,
    Cached,
    Buffers,
    Shmem,
    Slab,
    KernelStack,
    PageTables,
    SwapTotal,
    SwapFree,
  } = monitorSample;
  const load = cpuLoad(cpu, monitorPrevious?.cpu);
  children.push(Text(`CPU ${load ?? "--"}%`, { x: fieldLeft, y: 248 }));
  const width = W - 2 * fieldLeft;
  children.push(Card({ x: fieldLeft, y: 282, width, height: 120 }));
  const column = Math.floor(width / 40);
  monitorHistory.forEach((value, i) => {
    const height = Math.round((116 * value) / 100);
    if (height)
      children.push(Layer({ x: fieldLeft + i * column, y: 400 - height,
        width: column - 2, height, fill: monitorColors.cpu }));
  });
  const mib = (value) => Math.round(value / 1024);
  if (MemTotal > 0 && MemAvailable >= 0) {
    const used = Math.max(0, MemTotal - MemAvailable);
    children.push(Text(`RAM USED ${mib(used)} / ${mib(MemTotal)} MiB`, { x: fieldLeft, y: 428, color: monitorColors.ram }));
    children.push(MonitorBar(fieldLeft, 462, width, 13, (used * 100) / MemTotal, monitorColors.ram));
    children.push(Text(`AVAILABLE ${mib(MemAvailable)} MiB`, { x: fieldLeft, y: 491, color: monitorColors.ram }));
  } else children.push(Text("RAM UNAVAILABLE", { x: fieldLeft, y: 428, color: ink }));
  const fileCache = [Cached, Shmem, Buffers].every(Number.isFinite)
    ? Math.max(0, Cached - Shmem) + Buffers
    : null;
  const kernel = [Slab, KernelStack, PageTables].every(Number.isFinite)
    ? Slab + KernelStack + PageTables
    : null;
  const memoryRows = [
    ["ANON PAGES", AnonPages, monitorColors.anon],
    ["FILE CACHE + BUFFERS", fileCache, monitorColors.cache],
    ["KERNEL STRUCTURES", kernel, monitorColors.kernel],
    ["FREE PAGES", MemFree, monitorColors.free],
  ];
  memoryRows.forEach(([label, value, color], i) => {
    const y = 530 + i * 35;
    children.push(Layer({ x: fieldLeft, y: y + 3, width: 12, height: 14, fill: color }));
    children.push(Text(label, { x: fieldLeft + 24, y, color }));
    const amount = Number.isFinite(value) ? `${mib(value)} MiB` : "--";
    children.push(Text(amount, { x: W - fieldLeft - amount.length * fieldAdvance, y }));
  });
  if (SwapTotal > 0 && SwapFree >= 0)
    children.push(Text(`SWAP ${mib(SwapTotal - SwapFree)} / ${mib(SwapTotal)} MiB`, { x: fieldLeft, y: 671, color: ink }));
  children.push(Text("CPU CORES", { x: fieldLeft, y: 699, color: ink }));
  const count = Math.min(32, Math.max(cores.length, configured));
  if (!count) children.push(Text("NO CORE DATA", { x: fieldLeft, y: 727, color: ink }));
  const cell = Math.floor(width / 2);
  for (let i = 0; i < count; i++) {
    const x = fieldLeft + (i % 2) * cell;
    const y = 727 + Math.floor(i / 2) * 40;
    const core = cores[i];
    const value = cpuLoad(core, monitorPrevious?.cores[i]);
    children.push(Text(core
        ? `C${i} ${value ?? "--"}% ${core.mhz || "--"} MHz`
        : `C${i} ${cpu ? "OFFLINE" : "NO DATA"}`, { x, y }));
    if (core) children.push(MonitorBar(x, y + 26, cell - 25, 7, value));
  }
  return Layer({}, children);
}

function MonitorProcesses() {
  const children = [];
  const previous = new Map(
    (monitorPrevious?.processes || []).map((row) => [row.pid, row]),
  );
  const elapsed = (monitorAt - monitorPreviousAt) / 1000;
  const { processes, ticksPerSecond } = monitorSample;
  const rows = (processes || [])
    .map((row) => {
      const old = previous.get(row.pid);
      const cpu =
        old && old.start === row.start && elapsed > 0 && ticksPerSecond > 0
          ? Math.max(
              0,
              Math.round(
                ((row.ticks - old.ticks) * 100) / (ticksPerSecond * elapsed),
              ),
            )
          : null;
      return { ...row, cpu };
    })
    .sort(
      (a, b) =>
        (b[monitorSort] ?? -1) - (a[monitorSort] ?? -1) || a.pid - b.pid,
    );
  monitorPage = Math.min(monitorPage, Math.max(0, rows.length - monitorRows));
  children.push(MonitorButtons(monitorControls, 246));
  children.push(Text(`${monitorSort === "cpu" ? "CPU" : "RSS"}  ${rows.length ? monitorPage + 1 : 0} OF ${rows.length}`, { x: fieldLeft, y: 326, color: ink }));
  children.push(Text("PID     NAME         CPU% RSS MiB", { x: fieldLeft, y: 371, color: ink }));
  rows.slice(monitorPage, monitorPage + monitorRows).forEach((row, i) => {
    const name = row.name.replace(/[^A-Za-z0-9._-]/g, "?").slice(0, 12);
    const ram = row.rss == null ? "--" : (row.rss / 1024).toFixed(1);
    const line = `${String(row.pid).padEnd(8)}${name.padEnd(13)}${String(row.cpu ?? "--").padEnd(5)}${ram}`;
    const y = 412 + i * 62;
    if (i % 2 === 0)
      children.push(Layer({ x: fieldLeft - 6, y: y - 7, width: W - 2 * fieldLeft + 12, height: 46, fill: white }));
    children.push(Text(line, { x: fieldLeft, y }));
  });
  if (!rows.length) children.push(Text("NO PROCESS DATA", { x: fieldLeft, y: 430, color: ink }));
  return Layer({}, children);
}

function MonitorScreen() {
  return Layer({}, [
    MonitorButtons(monitorTabs, 164),
    !monitorSample ? Text("BOOT UPDATE REQUIRED", { y: 310, align: "center" }) :
      monitorTab === "summary" ? MonitorSummary() : MonitorProcesses(),
  ]);
}
