#!/usr/bin/env python3
"""Generate cohesive 32x32 transparent Suru-inspired Mongodroid launcher icons."""
from __future__ import annotations

import math
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SIZE = 32
TRANSPARENT = (0, 0, 0, 0)
INK = (35, 44, 62, 255)
PAPER = (255, 248, 229, 255)
WHITE = (255, 255, 255, 255)


class Canvas:
    def __init__(self) -> None:
        self.pixels = [[TRANSPARENT for _ in range(SIZE)] for _ in range(SIZE)]

    def pixel(self, x: int, y: int, color: tuple[int, int, int, int]) -> None:
        if 0 <= x < SIZE and 0 <= y < SIZE:
            self.pixels[y][x] = color

    def rect(self, x0: int, y0: int, x1: int, y1: int,
             color: tuple[int, int, int, int]) -> None:
        for y in range(max(0, y0), min(SIZE, y1 + 1)):
            for x in range(max(0, x0), min(SIZE, x1 + 1)):
                self.pixel(x, y, color)

    def line(self, a: tuple[int, int], b: tuple[int, int],
             color: tuple[int, int, int, int], thickness: int = 1) -> None:
        x0, y0 = a
        x1, y1 = b
        dx, dy = abs(x1 - x0), -abs(y1 - y0)
        sx, sy = (1 if x0 < x1 else -1), (1 if y0 < y1 else -1)
        error = dx + dy
        radius = max(0, (thickness - 1) // 2)
        while True:
            self.rect(x0 - radius, y0 - radius, x0 + radius, y0 + radius, color)
            if x0 == x1 and y0 == y1:
                break
            twice = 2 * error
            if twice >= dy:
                error += dy
                x0 += sx
            if twice <= dx:
                error += dx
                y0 += sy

    def polygon(self, points: list[tuple[int, int]], color: tuple[int, int, int, int],
                outline: tuple[int, int, int, int] | None = None) -> None:
        ymin = max(0, min(y for _, y in points))
        ymax = min(SIZE - 1, max(y for _, y in points))
        xmin = max(0, min(x for x, _ in points))
        xmax = min(SIZE - 1, max(x for x, _ in points))
        for y in range(ymin, ymax + 1):
            for x in range(xmin, xmax + 1):
                inside = False
                j = len(points) - 1
                for i, (xi, yi) in enumerate(points):
                    xj, yj = points[j]
                    if (yi > y) != (yj > y):
                        cross = (xj - xi) * (y - yi) / (yj - yi) + xi
                        if x < cross:
                            inside = not inside
                    j = i
                if inside:
                    self.pixel(x, y, color)
        if outline:
            for i, point in enumerate(points):
                self.line(point, points[(i + 1) % len(points)], outline)

    def circle(self, cx: int, cy: int, radius: int,
               color: tuple[int, int, int, int],
               outline: tuple[int, int, int, int] | None = None) -> None:
        outer = radius * radius
        inner = max(0, radius - 1) ** 2
        for y in range(max(0, cy - radius), min(SIZE, cy + radius + 1)):
            for x in range(max(0, cx - radius), min(SIZE, cx + radius + 1)):
                d = (x - cx) ** 2 + (y - cy) ** 2
                if d <= outer:
                    self.pixel(x, y, outline if outline and d >= inner else color)

    def rounded_rect(self, x0: int, y0: int, x1: int, y1: int, radius: int,
                     color: tuple[int, int, int, int],
                     outline: tuple[int, int, int, int] | None = None) -> None:
        for y in range(max(0, y0), min(SIZE, y1 + 1)):
            for x in range(max(0, x0), min(SIZE, x1 + 1)):
                qx = max(x0 + radius, min(x1 - radius, x))
                qy = max(y0 + radius, min(y1 - radius, y))
                distance = (x - qx) ** 2 + (y - qy) ** 2
                if distance <= radius * radius:
                    edge = max(0, radius - 1) ** 2
                    self.pixel(x, y, outline if outline and distance >= edge else color)

    def gear(self, cx: int, cy: int, inner: int, outer: int,
             color: tuple[int, int, int, int]) -> None:
        for y in range(cy - outer, cy + outer + 1):
            for x in range(cx - outer, cx + outer + 1):
                dx, dy = x - cx, y - cy
                radius = math.hypot(dx, dy)
                angle = math.atan2(dy, dx)
                teeth = (math.cos(angle * 8) + 1) / 2
                edge = outer - 2 + round(teeth * 2)
                if inner <= radius <= edge:
                    self.pixel(x, y, color)


def save_png(path: Path, canvas: Canvas) -> None:
    def chunk(kind: bytes, data: bytes) -> bytes:
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    raw = b"".join(b"\0" + bytes(channel for pixel in row for channel in pixel)
                    for row in canvas.pixels)
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 9))
           + chunk(b"IEND", b""))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def draw_folder(accent: tuple[int, int, int, int], light: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.polygon([(4, 10), (12, 10), (15, 13), (28, 13), (27, 24), (5, 24)], INK)
    c.polygon([(5, 9), (13, 9), (16, 12), (27, 12), (26, 22), (5, 22)], accent, INK)
    c.polygon([(6, 10), (12, 10), (15, 13), (25, 13), (25, 15), (6, 15)], light)
    c.line((7, 18), (23, 18), (255, 255, 255, 110))
    return c


def draw_gear(accent: tuple[int, int, int, int], light: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.gear(16, 16, 7, 14, INK)
    c.gear(16, 15, 7, 13, accent)
    c.circle(16, 15, 5, INK)
    c.circle(16, 15, 3, light)
    c.circle(15, 14, 1, WHITE)
    return c


def draw_monitor(accent: tuple[int, int, int, int], sky: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.rounded_rect(3, 5, 29, 23, 3, INK)
    c.rounded_rect(5, 7, 27, 21, 2, sky)
    c.circle(22, 11, 2, (255, 211, 96, 255))
    c.polygon([(7, 18), (12, 13), (16, 17), (20, 14), (26, 19), (26, 20), (7, 20)], accent)
    c.line((16, 23), (16, 27), INK, 3)
    c.line((10, 28), (22, 28), INK, 3)
    c.line((7, 8), (14, 8), WHITE)
    return c


def draw_terminal(accent: tuple[int, int, int, int], light: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.rounded_rect(3, 5, 29, 26, 3, INK)
    c.rounded_rect(5, 7, 27, 24, 2, (29, 47, 59, 255))
    c.rect(6, 8, 26, 10, accent)
    c.circle(8, 9, 0, (255, 248, 229, 255))
    c.line((10, 14), (15, 17), light, 2)
    c.line((15, 17), (10, 20), light, 2)
    c.line((18, 20), (23, 20), (255, 197, 91, 255), 2)
    c.line((7, 6), (15, 6), WHITE)
    return c


def draw_calculator(accent: tuple[int, int, int, int], light: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.rounded_rect(7, 3, 25, 29, 3, INK)
    c.rounded_rect(9, 5, 23, 11, 1, light)
    c.line((11, 7), (18, 7), accent, 2)
    button_colors = [accent, (245, 180, 77, 255), light, (105, 192, 166, 255)]
    for i, (x, y) in enumerate([(10, 14), (16, 14), (22, 14),
                                (10, 20), (16, 20), (22, 20),
                                (10, 26), (16, 26), (22, 26)]):
        c.rounded_rect(x - 2, y - 2, x + 1, y + 1, 1, button_colors[i % len(button_colors)])
    c.line((9, 4), (15, 4), WHITE)
    return c


def draw_notes(accent: tuple[int, int, int, int], paper: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.polygon([(7, 3), (21, 3), (27, 9), (27, 28), (7, 28)], INK)
    c.polygon([(6, 2), (20, 2), (26, 8), (26, 27), (6, 27)], paper, INK)
    c.polygon([(20, 3), (20, 9), (26, 9)], (240, 216, 177, 255), INK)
    for y, width in [(13, 14), (17, 12), (21, 14), (24, 9)]:
        c.line((10, y), (10 + width, y), accent, 2)
    c.line((8, 4), (8, 8), WHITE)
    return c


def draw_gallery(accent: tuple[int, int, int, int], sky: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.rounded_rect(3, 5, 29, 27, 3, INK)
    c.rounded_rect(5, 7, 27, 25, 2, sky)
    c.circle(21, 12, 3, (255, 204, 92, 255))
    c.polygon([(6, 21), (12, 14), (17, 20), (21, 16), (27, 22), (27, 24), (6, 24)], accent)
    c.polygon([(6, 22), (13, 18), (18, 22), (22, 19), (27, 23), (27, 24), (6, 24)], (80, 148, 105, 255))
    c.line((7, 8), (14, 8), WHITE)
    return c


def draw_doom(accent: tuple[int, int, int, int], bone: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.circle(16, 15, 13, INK)
    c.circle(16, 14, 11, bone)
    c.polygon([(7, 17), (10, 13), (14, 14), (15, 18), (12, 20), (8, 20)], INK)
    c.polygon([(18, 14), (22, 13), (25, 17), (24, 20), (19, 20), (17, 18)], INK)
    c.rect(10, 21, 22, 24, accent)
    c.line((11, 22), (21, 22), bone)
    c.line((13, 25), (19, 25), INK)
    c.line((9, 7), (15, 5), WHITE)
    c.circle(16, 15, 1, (232, 183, 142, 255))
    return c


def draw_globe(accent: tuple[int, int, int, int], light: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.circle(16, 16, 13, INK)
    c.circle(16, 15, 11, light)
    c.line((5, 15), (27, 15), accent, 2)
    c.line((16, 4), (16, 26), accent, 2)
    c.line((12, 6), (12, 24), accent)
    c.line((20, 6), (20, 24), accent)
    c.line((9, 7), (23, 23), INK)
    c.line((7, 22), (24, 8), (91, 177, 145, 255), 2)
    c.circle(24, 8, 2, (246, 165, 79, 255))
    return c


def draw_package(accent: tuple[int, int, int, int], light: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    c.polygon([(16, 3), (28, 9), (28, 23), (16, 29), (4, 23), (4, 9)], INK)
    c.polygon([(16, 5), (26, 10), (16, 15), (6, 10)], light)
    c.polygon([(6, 12), (15, 17), (15, 26), (6, 21)], accent)
    c.polygon([(17, 17), (26, 12), (26, 21), (17, 26)], (101, 207, 167, 255))
    c.line((16, 17), (16, 26), INK)
    c.line((9, 10), (16, 14), WHITE)
    return c


def draw_chip(accent: tuple[int, int, int, int], light: tuple[int, int, int, int]) -> Canvas:
    c = Canvas()
    for y in (8, 13, 18, 23):
        c.line((4, y), (8, y), INK, 2)
        c.line((24, y), (28, y), INK, 2)
    for x in (9, 14, 19, 24):
        c.line((x, 4), (x, 8), INK, 2)
        c.line((x, 24), (x, 28), INK, 2)
    c.rounded_rect(7, 7, 25, 25, 3, INK)
    c.rounded_rect(9, 9, 23, 23, 2, accent)
    c.circle(16, 16, 6, light)
    c.circle(16, 16, 3, (76, 104, 182, 255))
    c.circle(16, 16, 1, (101, 207, 167, 255))
    c.line((10, 10), (15, 10), WHITE)
    return c


def generate() -> None:
    apps = {
        "calculadora": lambda: draw_calculator((80, 111, 190, 255), (241, 247, 255, 255)),
        "doom": lambda: draw_doom((193, 72, 59, 255), (242, 216, 174, 255)),
        "gallery": lambda: draw_gallery((236, 135, 80, 255), (119, 191, 208, 255)),
        "kgsl-probe": lambda: draw_chip((76, 104, 182, 255), (235, 248, 231, 255)),
        "mini-http": lambda: draw_globe((67, 117, 184, 255), (236, 247, 235, 255)),
        "notes": lambda: draw_notes((214, 91, 80, 255), PAPER),
        "terminal": lambda: draw_terminal((89, 180, 128, 255), (229, 244, 208, 255)),
    }
    for app, draw in apps.items():
        save_png(ROOT / "apps" / app / "icon.png", draw())

    # Built-ins are system-owned (not .hlapp packages), but share the same art style.
    system = {
        "files": draw_folder((232, 143, 57, 255), (255, 222, 151, 255)),
        "settings": draw_gear((81, 113, 190, 255), (235, 245, 255, 255)),
        "monitor": draw_monitor((92, 166, 111, 255), (183, 220, 232, 255)),
        "default": draw_package((130, 102, 182, 255), (239, 230, 255, 255)),
    }
    output = ["// Generated by tools/generate_app_icons.py; RGBA hex for 32x32 system icons.", "const builtinIconRgba = {"]
    for name, canvas in system.items():
        encoded = "".join(f"{channel:02x}" for row in canvas.pixels for pixel in row for channel in pixel)
        output.append(f'  {name}: "{encoded}",')
    output.append("};")
    (ROOT / "src" / "ui" / "builtin-icons.js").write_text("\n".join(output) + "\n", encoding="utf-8")


if __name__ == "__main__":
    generate()
