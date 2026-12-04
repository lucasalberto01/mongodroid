import { Container, Column, Row, Card, Text, Button, Drawing, hit } from "hello:ui";

if (typeof galleryList !== "function") throw new Error("Gallery requires a boot update");

const ink = 0x182336, paper = 0xf4f4f0;
const top = 128, rowHeight = 176, columns = 3, margin = 24;
const visibleRows = Math.max(1, Math.floor((appHeight - top) / rowHeight));
const parents = [];
const thumbnails = new Map();
let path = "", entries, offset = 0, pending = null, gesture = null;
const viewer = createImageViewer({ width: appWidth, bottom: appHeight, redraw: draw, label: text });

function readFolder() {
  entries = galleryList(path)?.filter(row => row.directory || /\.(png|jpe?g)$/i.test(row.name));
  entries?.sort((a, b) => Number(b.directory) - Number(a.directory) || a.name.localeCompare(b.name));
  if (!path) {
    const screenshots = entries?.findIndex(row => row.directory && row.name === "Screenshots");
    if (screenshots > 0) entries.unshift(...entries.splice(screenshots, 1));
  }
  offset = Math.min(offset, maxOffset());
  thumbnails.clear();
}

function maxOffset() {
  return Math.max(0, Math.ceil((entries?.length ?? 0) / columns) - visibleRows);
}

function visibleEntries() {
  return entries?.slice(offset * columns, (offset + visibleRows) * columns) ?? [];
}

function GalleryCard(entry, index) {
  const image = thumbnails.get(entry.name);
  const preview = image ? Drawing({ y: 6, height: 126 }, ({ x, y, width, height }) => {
    const scale = Math.min((width - 8) / image.width, height / image.height);
    const w = Math.max(1, Math.round(image.width * scale));
    const h = Math.max(1, Math.round(image.height * scale));
    imageDraw(image.pixels, image.width, image.height,
      x + Math.floor((width - w) / 2), y + Math.floor((height - h) / 2), w, h);
  }) : Text(entry.directory ? "FOLDER" : image === false ? "UNAVAILABLE" : "LOADING",
    { x: 12, y: 58, color: ink });
  return Card({ flex: 1, action: `entry:${index}` }, [
    preview,
    Text(entry.name.replace(/[^\x20-\x7e]/g, "?"),
      { margin: { horizontal: 6, top: 145 }, color: ink }),
  ]);
}

function draw() {
  if (viewer.isOpen()) {
    Container({}, [Drawing({}, () => viewer.draw())]);
    return;
  }
  const cards = visibleEntries().map(GalleryCard);
  const rows = [];
  for (let i = 0; i < cards.length; i += columns) {
    const row = cards.slice(i, i + columns);
    while (row.length < columns) row.push(Card({ flex: 1, fill: null }));
    rows.push(Row({ height: rowHeight - 8, gap: 8 }, row));
  }
  const max = maxOffset();
  const track = visibleRows * rowHeight;
  const thumb = Math.max(16, Math.floor(track * visibleRows / (visibleRows + max)));
  Container({ backgroundColor: paper }, [
    Text((`/home/${path}`).replace(/[^\x20-\x7e]/g, "?").slice(-28), { x: margin, y: 86 - appTop, color: ink }),
    Button("REFRESH", { x: appWidth - margin - 8 * fontAdvance, y: 68 - appTop,
      width: 8 * fontAdvance, height: top - 68, labelY: 18, action: "refresh", fill: paper }),
    Column({ margin: { left: margin, right: margin + 8, top: top - appTop }, gap: 8 }, rows),
    !entries?.length && Text(entries ? "NO IMAGES IN THIS FOLDER" : "HOME UNAVAILABLE",
      { x: margin, y: top + 24 - appTop, color: ink }),
    max > 0 && Card({ x: appWidth - 16, y: top - appTop + Math.round((track - thumb) * offset / max),
      width: 4, height: thumb, fill: 0x426082 }),
  ]);
}

function loadThumbnails() {
  if (pending) {
    const image = imageResult(pending.id);
    if (image === null) return;
    if (pending.path === path && entries?.includes(pending.entry)) {
      if (thumbnails.size >= 48) thumbnails.delete(thumbnails.keys().next().value);
      thumbnails.set(pending.entry.name, image);
      draw();
    }
    pending = null;
  }
  const entry = visibleEntries().find(row => !row.directory && !thumbnails.has(row.name));
  if (!entry) return;
  const id = imageStart(path, entry.name, 128);
  if (id === false) { thumbnails.set(entry.name, false); draw(); }
  else if (id) pending = { id, path, entry };
}

export function onTouch(phase, x, y) {
  if (phase === 9) {
    gesture = null;
    if (viewer.isOpen()) viewer.close();
    else if (parents.length) {
      const parent = parents.pop();
      path = parent.path;
      offset = parent.offset;
      readFolder();
    } else return false;
    draw();
    return true;
  }
  if (viewer.isOpen()) return viewer.touch(phase, x, y);
  if (phase === 4) { loadThumbnails(); return false; }
  if (phase === 0) gesture = { x, y, offset, action: hit(x, y), dragged: false };
  if (!gesture) return false;
  if (phase === 3) gesture = null;
  else if (phase === 1 || phase === 2) {
    const start = gesture;
    if (phase === 2) gesture = null;
    if (start.y >= top && (start.dragged || Math.abs(start.y - y) > 16)) {
      start.dragged = true;
      const next = Math.max(0, Math.min(maxOffset(), start.offset + Math.round((start.y - y) / (rowHeight / 2))));
      if (next !== offset) { offset = next; draw(); }
    } else if (phase === 2 && Math.abs(start.x - x) < 24 && Math.abs(start.y - y) <= 16) {
      const action = hit(x, y);
      if (action !== start.action) return false;
      if (action === "refresh") {
        offset = 0;
        readFolder();
      }
      else if (action.startsWith("entry:")) {
        const entry = visibleEntries()[Number(action.slice(6))];
        if (entry?.directory) {
          parents.push({ path, offset });
          path = path ? `${path}/${entry.name}` : entry.name;
          offset = 0;
          readFolder();
        } else if (entry) viewer.open(path, entry.name);
      }
      draw();
    }
  }
  return false;
}

readFolder();
draw();
