globalThis.createImageViewer = function ({ width, bottom, redraw, label }) {
  const top = 120,
    height = bottom - top;
  const background = 0x202733,
    white = 0xffffff;
  let name, path, request, image, failed, zoom, dx, dy, drag;

  function bounds() {
    const scale = Math.min(width / image.width, height / image.height) * zoom;
    return [
      Math.max(1, Math.round(image.width * scale)),
      Math.max(1, Math.round(image.height * scale)),
    ];
  }

  function draw() {
    if (!name) return;
    rect(0, 60, width, bottom - 60, background);
    if (image) {
      const [w, h] = bounds();
      imageDraw(
        image.pixels,
        image.width,
        image.height,
        Math.round((width - w) / 2 + dx),
        Math.round(top + (height - h) / 2 + dy),
        w,
        h,
      );
      rect(0, 60, width, top - 60, background);
    } else {
      label(16, 170, failed ? "CANNOT OPEN IMAGE" : "LOADING IMAGE", white);
    }
    if (image) {
      ["-", "FIT", "+"].forEach((caption, index) => {
        const x = Math.floor(
          (width * (index + 0.5)) / 3 - (caption.length * fontAdvance) / 2,
        );
        label(x, 83, caption, white);
      });
    } else
      label(16, 83, name.replace(/[^\x20-\x7e]/g, "?").slice(0, 36), white);
  }

  return {
    open(folder, filename) {
      path = folder;
      name = filename;
      request = image = drag = null;
      failed = false;
      zoom = 1;
      dx = dy = 0;
    },
    close() {
      name = request = image = drag = null;
    },
    isOpen() {
      return Boolean(name);
    },
    draw,
    touch(phase, x, y) {
      if (phase === 4 && !image && !failed) {
        if (!request) {
          request = imageStart(path, name, 1600);
          failed = request === false;
        } else {
          const result = imageResult(request);
          if (result === false) failed = true;
          else if (result) image = result;
        }
        if (image || failed) {
          redraw();
          return true;
        }
      }
      if (!image) return false;
      if (phase === 0) drag = { x, y, dx, dy };
      if (!drag) return false;
      if (phase === 3) drag = null;
      else if (phase === 2 && drag.y < top && y < top) {
        zoom =
          x < width / 3
            ? Math.max(1, zoom / 1.5)
            : x >= (width * 2) / 3
              ? Math.min(4, zoom * 1.5)
              : 1;
        dx = dy = 0;
        drag = null;
        redraw();
        return true;
      } else if ((phase === 1 || phase === 2) && drag.y >= top) {
        const [w, h] = bounds();
        const maxX = Math.max(0, (w - width) / 2),
          maxY = Math.max(0, (h - height) / 2);
        const nextX = Math.max(-maxX, Math.min(maxX, drag.dx + x - drag.x));
        const nextY = Math.max(-maxY, Math.min(maxY, drag.dy + y - drag.y));
        if (phase === 2) drag = null;
        if (nextX !== dx || nextY !== dy) {
          dx = nextX;
          dy = nextY;
          redraw();
          return true;
        }
      } else if (phase === 2) drag = null;
      return false;
    },
  };
};
