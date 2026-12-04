// Internal layout node. Container is reserved for the framebuffer root.
function Layer(props = {}, children = []) {
  return { props, children };
}

function Column(props, children) {
  return Layer({ ...props, flow: "column" }, children);
}

function Row(props, children) {
  return Layer({ ...props, flow: "row" }, children);
}

function Card(props, children) {
  return Layer({ fill: white, ...props }, children);
}

function Drawing(props, paint) {
  return Layer({ ...props, paint });
}

function Text(value, props = {}) {
  const { color = ink, align = "left", ...layout } = props;
  return Drawing({ height: glyphHeight, ...layout }, ({ x, y, width }, visible) => {
    if (y < visible.y || y + glyphHeight > visible.y + visible.height) return;
    if (align === "center" && x === 0 && width === W && visible.width === W) {
      text(y, value, color);
      return;
    }
    const labelWidth = [...value].length * fieldAdvance;
    const offset = align === "center" ? Math.max(0, Math.floor((width - labelWidth) / 2)) : 0;
    [...value].forEach((letter, index) => {
      const left = x + offset + index * fieldAdvance;
      if (left >= visible.x && left + fieldAdvance <= visible.x + visible.width)
        keyText(left, y, letter, color);
    });
  });
}

function Button(label, props = {}) {
  const { color = ink, labelY, border = 0, borderColor = ink, ...layout } = props;
  const text = Text(label, { y: labelY, align: "center", color });
  return Card({ radius: 12, ...layout }, [
    border > 0 && Layer({ backgroundColor: borderColor, padding: border }, [
      Card({ backgroundColor: layout.backgroundColor ?? layout.fill ?? white }),
    ]),
    labelY == null ? Row({ alignItems: "center" }, [text]) : text,
  ]);
}

function Input(value, props = {}, content) {
  const { placeholder = "", focused = false, cursor: position, inset = fieldInset, textY = 25, border = 3, caretY = 17, caretHeight = 38, fill = white, ...layout } = props;
  return Layer({ ...layout, fill: border ? (focused ? 0x426082 : ink) : fill }, [
    border > 0 && Layer({ padding: border }, [Layer({ fill })]),
    ...(content ?? [Text(value || placeholder, { x: inset, y: textY, color: value ? ink : 0x555555 }), focused && position != null && Caret(Math.max(0, inset + position * fieldAdvance), caretY, caretHeight)]),
  ]);
}

function Select(options, props = {}) {
  const { value, onChange, optionFill = paper, ...layout } = props;
  return Row(
    layout,
    options.map((option) => {
      const selected = option.value === value;
      const onPress = onChange && (() => onChange(option.value));
      return Button(option.label, {
        ...option.layout,
        action: option.action,
        key: option.value,
        onPress,
        fill: selected || (option.action && typeof pressed !== "undefined" && pressed === option.action)
          ? launcherAccent : optionFill,
      });
    }),
  );
}

function Icon(bitmap, props) {
  const { scale, color, bitmapWidth = 8, ...layout } = props;
  const mask = 1 << (bitmapWidth - 1);
  return Drawing({ width: bitmapWidth * scale, height: bitmap.length * scale, ...layout }, ({ x, y }) => {
    bitmap.forEach((row, dy) => {
      for (let dx = 0; dx < bitmapWidth; dx++)
        if (row & (mask >>> dx)) rect(x + dx * scale, y + dy * scale, scale, scale, color);
    });
  });
}

function BitmapIcon(pixels, props) {
  const { size = 32, scale = 2, background = 0, ...layout } = props;
  const bitmap = pixels instanceof Uint8Array ? pixels : new Uint8Array(pixels);
  return Drawing({ width: size * scale, height: size * scale, ...layout }, ({ x, y }) => {
    const br = (background >> 16) & 255, bg = (background >> 8) & 255, bb = background & 255;
    const colorAt = (offset) => {
      const alpha = bitmap[offset + 3];
      if (!alpha) return -1;
      const inverse = 255 - alpha;
      const red = (bitmap[offset] * alpha + br * inverse + 127) / 255 | 0;
      const green = (bitmap[offset + 1] * alpha + bg * inverse + 127) / 255 | 0;
      const blue = (bitmap[offset + 2] * alpha + bb * inverse + 127) / 255 | 0;
      return (red << 16) | (green << 8) | blue;
    };
    for (let row = 0; row < size; row++) {
      let col = 0;
      while (col < size) {
        let color = colorAt((row * size + col) * 4);
        if (color < 0) { col++; continue; }
        let end = col + 1;
        while (end < size && colorAt((row * size + end) * 4) === color) end++;
        rect(x + col * scale, y + row * scale, (end - col) * scale, scale, color);
        col = end;
      }
    }
  });
}

function Caret(x, y, height) {
  return Drawing({ x, y, width: 2, height }, (bounds) => {
    caret = bounds;
    rect(bounds.x, bounds.y, 2, bounds.height, ink);
  });
}

function layoutEdges(value = 0) {
  if (typeof value === "number")
    return { top: value, right: value, bottom: value, left: value };
  const { horizontal = 0, vertical = 0, top = vertical, right = horizontal,
    bottom = vertical, left = horizontal } = value;
  return { top, right, bottom, left };
}

function flowChildren(children, inner, { flow, gap = 0 }) {
  const items = children.flatMap((node, index) => node ? [{ node, index }] : []);
  if (!flow || !items.some(({ node }) => node.props.flex > 0)) return items;

  const horizontal = flow === "row";
  const dimension = horizontal ? "width" : "height";
  let available = inner[dimension] - gap * Math.max(0, items.length - 1);
  let weight = 0;
  const measured = items.map(({ node, index }) => {
    const margin = layoutEdges(node.props.margin);
    const basis = node.props[dimension] ?? 0;
    const flex = Math.max(0, node.props.flex ?? 0);
    available -= basis + (horizontal ? margin.left + margin.right : margin.top + margin.bottom);
    weight += flex;
    return { node, index, basis, flex };
  });
  const free = Math.max(0, Math.floor(available));
  let usedWeight = 0;
  let distributed = 0;
  return measured.map(({ node, index, basis, flex }) => {
    usedWeight += flex;
    const end = Math.floor(free * usedWeight / weight);
    const mainSize = basis + end - distributed;
    distributed = end;
    return { node, index, mainSize };
  });
}

function layoutUI(component, viewport) {
  const layers = [];
  function visit(node, parent, clip, path, flow, alignItems, offset = 0, mainSize) {
    const { props, children } = node;
    const margin = layoutEdges(props.margin);
    let x = parent.x + (flow === "row" ? offset : 0) + (props.x ?? 0) + margin.left;
    let y = parent.y + (flow === "column" ? offset : 0) + (props.y ?? 0) + margin.top;
    const width = Math.max(0, (flow === "row" ? mainSize : undefined) ?? props.width ??
      parent.x + parent.width - x - margin.right);
    const height = Math.max(0, (flow === "column" ? mainSize : undefined) ?? props.height ??
      parent.y + parent.height - y - margin.bottom);
    const align = props.alignSelf ?? alignItems;
    if (align === "center" || align === "end") {
      const ratio = align === "center" ? 0.5 : 1;
      if (flow === "row")
        y += Math.floor(Math.max(0, parent.y + parent.height - y - height - margin.bottom) * ratio);
      if (flow === "column")
        x += Math.floor(Math.max(0, parent.x + parent.width - x - width - margin.right) * ratio);
    }
    const advance = flow === "row" ? width + margin.left + margin.right
      : flow === "column" ? height + margin.top + margin.bottom : 0;
    const left = Math.max(x, clip.x);
    const top = Math.max(y, clip.y);
    const right = Math.min(x + width, clip.x + clip.width);
    const bottom = Math.min(y + height, clip.y + clip.height);
    if (right <= left || bottom <= top) return advance;

    const bounds = { x, y, width, height };
    const visible = { x: left, y: top, width: right - left, height: bottom - top };
    const key = props.key == null ? path : `${path.slice(0, path.lastIndexOf("."))}:${props.key}`;
    const action = props.action || (props.onPress ? `@${key}` : "");
    const backgroundColor = props.backgroundColor ?? props.fill;
    if (backgroundColor != null || props.paint || action || props.block)
      layers.push({ bounds, visible, props, action, backgroundColor });

    const padding = layoutEdges(props.padding);
    const inner = {
      x: x + padding.left,
      y: y + padding.top,
      width: Math.max(0, width - padding.left - padding.right),
      height: Math.max(0, height - padding.top - padding.bottom),
    };
    let next = 0;
    for (const { node: child, index, mainSize } of flowChildren(children, inner, props)) {
      next += visit(child, inner, visible, `${path}.${index}`, props.flow, props.alignItems,
        next, mainSize) + (props.gap ?? 0);
    }
    return advance;
  }
  if (component) visit(component, viewport, viewport, "0");
  return layers;
}

const uiTop = typeof appTop === "number" ? appTop : 0;
const uiViewport = { x: 0, y: uiTop, width: W, height: displayHeight - uiTop };
let uiLayers = [];

function Container(props, children) {
  uiLayers = render(Layer(props, children));
}

function render(component, viewport = uiViewport) {
  const layers = layoutUI(component, viewport);
  for (const { bounds, visible, props, backgroundColor } of layers) {
    if (backgroundColor != null) {
      const radius = Math.max(0, Math.min(Math.floor(props.radius ?? 0), Math.floor(Math.min(bounds.width, bounds.height) / 2)));
      if (!radius) rect(visible.x, visible.y, visible.width, visible.height, backgroundColor);
      else {
        // Recorta os cantos sem alterar a área de toque do componente.
        const centerTop = Math.max(visible.y, bounds.y + radius);
        const centerBottom = Math.min(visible.y + visible.height, bounds.y + bounds.height - radius);
        if (centerBottom > centerTop) rect(visible.x, centerTop, visible.width, centerBottom - centerTop, backgroundColor);
        for (let edge = 0; edge < radius; edge++) {
          const inset = radius - Math.floor(Math.sqrt(Math.max(0, radius * radius - (radius - edge - 0.5) ** 2)));
          const left = Math.max(visible.x, bounds.x + inset);
          const right = Math.min(visible.x + visible.width, bounds.x + bounds.width - inset);
          for (const row of [bounds.y + edge, bounds.y + bounds.height - 1 - edge])
            if (right > left && row >= visible.y && row < visible.y + visible.height)
              rect(left, row, right - left, 1, backgroundColor);
        }
      }
    }
    if (props.paint) props.paint(bounds, visible);
  }
  return layers;
}

function hit(x, y) {
  for (let i = uiLayers.length - 1; i >= 0; i--) {
    const { visible, props, action } = uiLayers[i];
    if ((action || props.block) && x >= visible.x && x < visible.x + visible.width && y >= visible.y && y < visible.y + visible.height) return action || "";
  }
  return "";
}

function componentPress(action) {
  const target = uiLayers.find((layer) => layer.action === action && layer.props.onPress);
  if (!target) return false;
  target.props.onPress();
  return true;
}
