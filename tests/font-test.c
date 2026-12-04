#include "graphics/framebuffer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void ui_copy_rows(const struct ui *ui, unsigned char *to, const unsigned char *from, int top, int bottom) {
  memcpy(to + (size_t)top * ui->stride, from + (size_t)top * ui->stride, (size_t)(bottom - top) * ui->stride);
}

int main(void) {
  enum { WIDTH = 100, HEIGHT = 60 };
  u32 front[WIDTH * HEIGHT], back[WIDTH * HEIGHT];
  for (int i = 0; i < WIDTH * HEIGHT; i++) front[i] = 0x00112233, back[i] = 0;
  struct fb_var_screeninfo mode = { .xres = WIDTH, .yres = HEIGHT,
    .red = {16, 8, 0}, .green = {8, 8, 0}, .blue = {0, 8, 0} };
  struct ui ui = { .mode = &mode, .pixels = (unsigned char *)back, .stride = WIDTH * 4,
    .copy_from = (const unsigned char *)front, .sync_top = 0, .sync_bottom = HEIGHT,
    .dirty_top = HEIGHT, .dirty_bottom = 0 };
  assert(font_text_width("Açã") == 3 * FONT_ADVANCE);
  assert(font_draw_text(&ui, 5, 10, "Açã", 0x00ffffff));
  assert(!ui.copy_from && ui.dirty_top == 10 && ui.dirty_bottom == 10 + FONT_HEIGHT);
  int changed[3] = {0}, blended = 0;
  for (int y = 0; y < HEIGHT; y++) for (int x = 0; x < WIDTH; x++) {
    u32 pixel = back[y * WIDTH + x];
    if (pixel != 0x00112233) {
      assert(y >= 10 && y < 10 + FONT_HEIGHT && x >= 5 && x < 5 + 3 * FONT_ADVANCE);
      changed[(x - 5) / FONT_ADVANCE]++;
      if (pixel != 0x00ffffff) blended++;
    }
  }
  assert(changed[0] && changed[1] && changed[2] && blended);
  assert(font_draw_text(&ui, WIDTH - 3, HEIGHT - 3, "A", 0x00ffffff));
  puts("font: UTF-8, métricas, clipping e antialias OK");
  return 0;
}
