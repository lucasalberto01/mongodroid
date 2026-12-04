const noteTop = spacing.files.editorTop;

let filePath = "",
  fileRows = [],
  filePage = 0,
  fileMode = "",
  fileTarget = null;
const usbFileRoot = "/usb";
function filesOnUSB() {
  return filePath === usbFileRoot || filePath.startsWith(`${usbFileRoot}/`);
}
let fileDraft = "",
  fileNotice = "",
  fileClipboard = null;
const fileViewer =
  typeof createImageViewer === "function"
    ? createImageViewer({
        width: W,
        bottom: dockY,
        redraw: draw,
        label: textAt,
      })
    : null;
const filesPerPage = 10;
const fileListActions = [
  ["folder", "FOLDER"],
  ["create", "TXT +"],
  ["paste", "PASTE"],
  ["refresh", "REFRESH"],
  ["prev", "PREV"],
  ["next", "NEXT"],
];
const fileItemActions = [
  ["open", "OPEN"],
  ["copy", "COPY"],
  ["move", "MOVE"],
  ["rename", "RENAME"],
  ["remove", "DELETE"],
];
const fileConfirmActions = [
  ["cancel", "CANCEL"],
  ["confirm", "DELETE"],
];
const fileNameActions = [
  ["cancel", "CANCEL"],
  ["apply", "APPLY"],
];
const fileIcons = {
  folder: [0x70, 0x88, 0xff, 0x81, 0x81, 0x81, 0xff],
  create: [0x78, 0x4c, 0x46, 0x7e, 0x48, 0x5c, 0x48],
  paste: [0x3c, 0x7e, 0x42, 0x5a, 0x42, 0x42, 0x7e],
  prev: [0x08, 0x10, 0x20, 0x7e, 0x20, 0x10, 0x08],
  refresh: [0x1c, 0x22, 0x40, 0x4e, 0x42, 0x22, 0x1c],
  next: [0x10, 0x08, 0x04, 0x7e, 0x04, 0x08, 0x10],
  open: [0x70, 0x88, 0xfe, 0x83, 0x85, 0x89, 0xfe],
  rename: [0x06, 0x09, 0x12, 0x24, 0x48, 0x50, 0x60],
  copy: [0x78, 0x48, 0x5e, 0x52, 0x72, 0x12, 0x1e],
  move: [0x08, 0x0c, 0x7e, 0x7f, 0x7e, 0x0c, 0x08],
  remove: [0x18, 0x7e, 0x24, 0x24, 0x24, 0x24, 0x3c],
  cancel: [0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0],
  apply: [0x02, 0x04, 0x08, 0x50, 0x20, 0, 0],
};
const fileToolbarY = spacing.files.toolbarTop,
  fileToolbarHeight = 88;
const fileListY = spacing.files.listTop,
  fileRowHeight = 76;

function refreshFiles() {
  const rows = typeof homeFiles === "function" ? homeFiles("list", filePath) : null;
  fileRows = (rows || []).sort((a, b) => Number(b.directory) - Number(a.directory) || a.name.localeCompare(b.name));
  if (!filePath) {
    const screenshots = fileRows.findIndex(row => row.directory && row.name === "Screenshots");
    if (screenshots > 0) fileRows.unshift(...fileRows.splice(screenshots, 1));
  }
  if (rows && !filePath && typeof storageMode === "function")
    fileRows.unshift({
      name: "USB DRIVE",
      directory: true,
      size: 0,
      usbRoot: true,
    });
  filePage = Math.min(filePage, Math.max(0, fileRows.length - filesPerPage));
  if (!rows) {
    if (filesOnUSB() && typeof storageMode === "function" && storageMode()) fileNotice = "USB DRIVE IS IN USE BY THE PC";
    else fileNotice = typeof homeFiles === "function" ? "FOLDER UNAVAILABLE" : "BOOT UPDATE REQUIRED";
  } else if (fileNotice === "USB DRIVE IS IN USE BY THE PC") fileNotice = "";
}

function fileActions() {
  if (fileMode === "editor") return [];
  if (fileMode === "item") {
    if (fileTarget.usbRoot) return fileItemActions.slice(0, 1);
    return fileTarget.directory ? fileItemActions.filter(([action]) => action !== "copy") : fileItemActions;
  }
  if (fileMode === "delete") return fileConfirmActions;
  return fileMode ? fileNameActions : fileListActions;
}

function FileToolbar() {
  const actions = fileActions();
  return Row(
    { margin: { horizontal: fieldLeft + Math.floor(spacing.files.toolbarGap / 2), top: fileToolbarY },
      height: fileToolbarHeight, gap: spacing.files.toolbarGap },
    actions.map(([action, label]) => {
      const danger = action === "remove" || action === "confirm";
      const color = danger ? 0x8b3543 : action === "paste" && !fileClipboard ? 0x7b8796 : ink;
      const id = `file:${action}`;
      const fill = pressed === id || (action === "paste" && fileClipboard) ? launcherAccent : danger ? 0xf3e1e2 : white;
      return Card({ flex: 1, action: id, fill }, [
        Column({ alignItems: "center", padding: { top: 10 }, gap: 14 }, [
          Icon(fileIcons[action === "confirm" ? "remove" : action], { scale: 4, color }),
          Text(label, { align: "center", color }),
        ]),
      ]);
    }),
  );
}

function FileRow(row, index) {
  const action = `fileRow:${index}`;
  const name = [...row.name];
  return Card(
    {
      height: fileRowHeight - spacing.listGap,
      radius: 8,
      action,
      fill: pressed === action ? launcherAccent : white,
    },
    [
      Icon(fileIcons[row.directory ? "folder" : "create"], {
        x: 13,
        y: 22,
        scale: 4,
        color: row.directory ? 0x956019 : 0x426082,
      }),
      Text(name.length > 29 ? name.slice(0, 26).join("") + "..." : row.name, {
        x: 62,
        y: 10,
      }),
      Text(row.directory ? "Folder" : `${row.size} B`, {
        x: 62,
        y: 40,
        color: 0x42516a,
      }),
    ],
  );
}

function FileNamePanel() {
  const title = fileMode === "delete" ? "DELETE THIS ITEM?" : fileMode === "item" ? fileTarget.name : fileMode === "rename" ? "RENAME" : "ENTER NAME";
  const name = fileDraft.slice(-32);
  return Layer({}, [
    Text(title.slice(0, 34), { x: fieldLeft, y: 370 }),
    keyboardOpen &&
      Input(name, {
        x: fieldLeft,
        y: 425,
        width: W - 2 * fieldLeft,
        height: 62,
        border: 0,
        inset: 10,
        textY: 20,
        caretY: 15,
        caretHeight: 30,
        focused: true,
        cursor: [...name].length,
      }),
  ]);
}

function FilesScreen() {
  if (fileMode === "editor") return FileEditor(fileDraft, fileNotice);
  const shownPath = filesOnUSB() ? filePath : `/home/${filePath}`;
  const clipboardNotice = fileClipboard && `${fileClipboard.action.toUpperCase()}: ${fileClipboard.name}`;
  return Layer({}, [
    Text(shownPath.slice(-34), { x: fieldLeft, y: 174 }),
    Text((fileNotice || clipboardNotice || "").slice(0, 34), {
      x: fieldLeft,
      y: 218,
    }),
    FileToolbar(),
    fileMode
      ? FileNamePanel()
      : Layer({}, [
          Text(`${fileRows.length ? filePage + 1 : 0} OF ${fileRows.length}`, {
            x: fieldLeft,
            y: 364,
          }),
          Column({ margin: { top: fileListY, horizontal: fieldLeft }, gap: spacing.listGap },
            fileRows.slice(filePage, filePage + filesPerPage).map(FileRow)),
        ]),
  ]);
}

function handleFileAction(action) {
  fileNotice = "";
  if (action === "refresh") {
    filePage = 0;
    refreshFiles();
  } else if (action === "prev" || action === "next") {
    filePage = Math.max(0, filePage + (action === "next" ? filesPerPage : -filesPerPage));
    refreshFiles();
  } else if (action === "cancel") {
    keyboardOpen = false;
    fileMode = "";
  } else if (action === "folder" || action === "create" || action === "rename") {
    fileDraft = action === "rename" ? fileTarget.name : "";
    fileMode = action;
    keyboardMode = 0;
    keyboardOpen = true;
  } else if (action === "apply") {
    const name = fileDraft.trim();
    const ok =
      fileMode === "rename"
        ? homeFiles("move", filePath, fileTarget.name, filePath, name)
        : homeFiles(fileMode === "folder" ? "mkdir" : "create", filePath, fileMode === "create" && !name.endsWith(".txt") && name ? `${name}.txt` : name);
    if (ok) {
      fileMode = "";
      keyboardOpen = false;
      refreshFiles();
    } else fileNotice = "COULD NOT SAVE NAME";
  } else if (action === "open") {
    if (fileTarget.directory) {
      filePath = fileTarget.usbRoot ? usbFileRoot : [filePath, fileTarget.name].filter(Boolean).join("/");
      filePage = 0;
      fileMode = "";
      refreshFiles();
      return;
    }
    if (/\.(png|jpe?g)$/i.test(fileTarget.name)) {
      if (!fileViewer) {
        fileNotice = "BOOT UPDATE REQUIRED";
        return;
      }
      fileViewer.open(filePath, fileTarget.name);
      navigate("image");
      return;
    }
    const value = /\.txt$/i.test(fileTarget.name) ? homeFiles("read", filePath, fileTarget.name) : null;
    if (typeof value !== "string") fileNotice = "PNG, JPEG OR SMALL TXT FILES";
    else {
      fileDraft = value;
      noteBack = 0;
      fileMode = "editor";
      keyboardMode = 0;
    }
  } else if (action === "remove") {
    fileMode = "delete";
    fileNotice = fileTarget.name.slice(0, 34);
  } else if (action === "confirm") {
    fileNotice = homeFiles("delete", filePath, fileTarget.name) ? "DELETED" : "FAILED OR FOLDER NOT EMPTY";
    fileMode = "";
    refreshFiles();
  } else if (action === "copy" || action === "move") {
    fileClipboard = {
      action,
      path: filePath,
      name: fileTarget.name,
      directory: fileTarget.directory,
    };
    fileMode = "";
    fileNotice = "OPEN DESTINATION AND PASTE";
  } else if (action === "paste") {
    if (!fileClipboard) {
      fileNotice = "SELECT COPY OR MOVE FIRST";
      return;
    }
    const { action: transfer, path, name, directory } = fileClipboard;
    const sourceOnUSB = path === usbFileRoot || path.startsWith(`${usbFileRoot}/`);
    if ((sourceOnUSB || filesOnUSB()) && typeof storageMode === "function" && storageMode()) {
      fileNotice = "USB DRIVE IS IN USE BY THE PC";
    } else if (directory && sourceOnUSB !== filesOnUSB()) {
      fileNotice = "VOLUME TRANSFER: FILES ONLY";
    } else if (fileRows.some((row) => !row.usbRoot && row.name === name)) {
      fileNotice = "NAME ALREADY EXISTS HERE";
    } else if (homeFiles(transfer, path, name, filePath, name)) {
      if (transfer === "move") fileClipboard = null;
      fileNotice = transfer === "move" ? "MOVED" : "COPIED";
      refreshFiles();
    } else fileNotice = transfer === "move" ? "COULD NOT MOVE" : "COULD NOT COPY";
  }
}

let noteBack = 0;
function noteLayout(note) {
  const bottom = (keyboardOpen ? keyboardTop : dockY) - 92;
  const columns = Math.floor((W - 2 * (fieldLeft + fieldInset)) / fieldAdvance) - 1;
  const lines = note.split("\n").flatMap((line) => {
    const wrapped = [];
    for (let i = 0; i < line.length; i += columns) wrapped.push(line.slice(i, i + columns));
    if (line.length % columns === 0) wrapped.push("");
    return wrapped;
  });
  const lineHeight = glyphHeight + 10;
  return {
    bottom,
    lines,
    lineHeight,
    rows: Math.floor((bottom - noteTop - 30) / lineHeight),
  };
}

function FileEditor(note, notice) {
  const { bottom, lines, lineHeight, rows } = noteLayout(note);
  const limit = Math.max(0, lines.length - rows);
  const start = limit - Math.min(limit, noteBack);
  const visible = lines.slice(start, start + rows);
  const width = W - 2 * fieldLeft;
  return Layer({ x: fieldLeft, width }, [
    Input(note, { y: noteTop, width, height: bottom - noteTop, action: "noteInput" }, [
      Column(
        { padding: { left: fieldInset, top: spacing.files.editorTextTop } },
        visible.map((line) => Text(line, { height: lineHeight })),
      ),
      keyboardOpen && start === limit && visible.length > 0
        ? Caret(fieldInset + visible.at(-1).length * fieldAdvance,
          spacing.files.editorTextTop - 2 + (visible.length - 1) * lineHeight, glyphHeight + 4)
        : !note &&
          Text("Tap to edit this file", {
            x: fieldInset,
            y: spacing.files.editorTextTop,
            color: 0x555555,
          }),
    ]),
    Layer({ y: bottom, width: 100, height: 66, action: "saveNote" }, [Text("SAVE", { x: 8, y: 24 })]),
    Text(notice, { x: 110, y: bottom + 24 }),
  ]);
}
