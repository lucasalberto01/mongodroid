#include "framebuffer.h"
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

/* Ubuntu Mono, UFL 1.0: um atlas de células fixas, construído uma vez. */
static const unsigned char font_data[] = {
#include "ubuntu_mono_ttf.inc"
};
enum { FIRST_GLYPH = 32, LAST_GLYPH = 255, GLYPHS = LAST_GLYPH - FIRST_GLYPH + 1 };
static unsigned char atlas[GLYPHS][FONT_HEIGHT][FONT_ADVANCE];
static int font_state;

static int prepare_font(void) {
  if (font_state) return font_state > 0;
  font_state = -1;
  stbtt_fontinfo font;
  int offset = stbtt_GetFontOffsetForIndex(font_data, 0);
  if (offset < 0 || !stbtt_InitFont(&font, font_data, offset)) return 0;
  float scale = stbtt_ScaleForPixelHeight(&font, FONT_HEIGHT);
  int ascent, descent, gap;
  stbtt_GetFontVMetrics(&font, &ascent, &descent, &gap);
  int baseline = (int)(ascent * scale + 0.5f);
  for (int c = FIRST_GLYPH; c <= LAST_GLYPH; c++) {
    if (!stbtt_FindGlyphIndex(&font, c)) continue;
    int x0, y0, x1, y1;
    stbtt_GetCodepointBitmapBox(&font, c, scale, scale, &x0, &y0, &x1, &y1);
    int width = x1 - x0, height = y1 - y0;
    if (width <= 0 || height <= 0 || width > 64 || height > 64) continue;
    unsigned char bitmap[64 * 64];
    stbtt_MakeCodepointBitmap(&font, bitmap, width, height, width, scale, scale, c);
    for (int y = 0; y < height; y++) {
      int target_y = baseline + y0 + y;
      if (target_y < 0 || target_y >= FONT_HEIGHT) continue;
      for (int x = 0; x < width; x++) {
        int target_x = x0 + x;
        if (target_x >= 0 && target_x < FONT_ADVANCE)
          atlas[c - FIRST_GLYPH][target_y][target_x] = bitmap[y * width + x];
      }
    }
  }
  return (font_state = 1);
}

/* Decodifica UTF-8 sem depender do locale do init. */
static unsigned next_char(const unsigned char **input) {
  const unsigned char *p = *input;
  unsigned c = *p++;
  if (c >= 0xc2 && c <= 0xdf && (p[0] & 0xc0) == 0x80) {
    c = ((c & 31) << 6) | (p[0] & 63); p++;
  } else if (c >= 0xe0 && c <= 0xef && p[0] && (p[0] & 0xc0) == 0x80 && p[1] && (p[1] & 0xc0) == 0x80) {
    c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63); p += 2;
  } else if (c >= 0xf0 && c <= 0xf4 && p[0] && (p[0] & 0xc0) == 0x80 && p[1] && (p[1] & 0xc0) == 0x80 && p[2] && (p[2] & 0xc0) == 0x80) {
    c = 0xfffd; p += 3;
  } else if (c >= 128) c = 0xfffd;
  *input = p;
  return c;
}

int font_text_width(const char *text) {
  const unsigned char *p = (const unsigned char *)text;
  int width = 0;
  while (*p) { next_char(&p); width += FONT_ADVANCE; }
  return width;
}

int font_draw_text(struct ui *ui, int x, int y, const char *text, u32 color) {
  if (!prepare_font()) return 0;
  int top = y < 0 ? 0 : y;
  int bottom = y + FONT_HEIGHT > (int)ui->mode->yres ? ui->mode->yres : y + FONT_HEIGHT;
  if (top >= bottom) return 1;
  if (ui->copy_from) {
    ui_copy_rows(ui, ui->pixels, ui->copy_from, ui->sync_top, ui->sync_bottom);
    ui->copy_from = NULL;
  }
  if (top < ui->dirty_top) ui->dirty_top = top;
  if (bottom > ui->dirty_bottom) ui->dirty_bottom = bottom;
  const unsigned char *p = (const unsigned char *)text;
  while (*p) {
    unsigned c = next_char(&p);
    if (c < FIRST_GLYPH || c > LAST_GLYPH) c = '?';
    for (int row = top; row < bottom; row++) {
      u32 *pixels = (u32 *)(ui->pixels + (size_t)row * ui->stride);
      for (int col = 0; col < FONT_ADVANCE; col++) {
        int px = x + col;
        if (px < 0 || px >= (int)ui->mode->xres) continue;
        unsigned alpha = atlas[c - FIRST_GLYPH][row - y][col];
        if (!alpha) continue;
        u32 old = pixels[px], result = old;
        const struct fb_bitfield fields[] = { ui->mode->red, ui->mode->green, ui->mode->blue };
        for (unsigned i = 0; i < 3; i++) {
          struct fb_bitfield f = fields[i];
          if (!f.length || f.length > 8 || f.offset + f.length > 32) continue;
          u32 mask = (1u << f.length) - 1;
          u32 before = (old >> f.offset) & mask, after = (color >> f.offset) & mask;
          u32 mixed = (before * (255 - alpha) + after * alpha + 127) / 255;
          result = (result & ~(mask << f.offset)) | (mixed << f.offset);
        }
        pixels[px] = result;
      }
    }
    x += FONT_ADVANCE;
  }
  return 1;
}
