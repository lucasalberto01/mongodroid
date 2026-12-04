#ifndef HELLO_GRAPHICS_FRAMEBUFFER_H
#define HELLO_GRAPHICS_FRAMEBUFFER_H

#include "system/platform.h"
#include <stddef.h>

/* ioctl framebuffer */
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOPUT_VSCREENINFO 0x4601
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOPAN_DISPLAY 0x4606
#define FBIOBLANK 0x4611
#define FB_BLANK_UNBLANK 0
#define FB_BLANK_POWERDOWN 4

/* ------------------------------------------------------------------ */
/* Estruturas framebuffer (layout do kernel, ARM32: long = 4 bytes)    */
/* ------------------------------------------------------------------ */
struct fb_bitfield {
  u32 offset, length, msb_right;
};

struct fb_var_screeninfo {
  u32                xres, yres, xres_virtual, yres_virtual;
  u32                xoffset, yoffset;
  u32                bits_per_pixel, grayscale;
  struct fb_bitfield red, green, blue, transp;
  u32                nonstd, activate, height, width, accel_flags;
  u32                pixclock, left_margin, right_margin, upper_margin, lower_margin;
  u32                hsync_len, vsync_len, sync, vmode, rotate, colorspace;
  u32                reserved[4];
};

struct fb_fix_screeninfo {
  char id[16];
  u32  smem_start;
  u32  smem_len;
  u32  type, type_aux, visual;
  u16  xpanstep, ypanstep, ywrapstep, pad;
  u32  line_length;
  u32  mmio_start, mmio_len, accel;
  u16  capabilities;
  u16  reserved[2];
};

struct ui {
  unsigned char                  *pixels;
  u32                             stride;
  const struct fb_var_screeninfo *mode;
  const unsigned char            *copy_from;
  size_t                          frame_bytes;
  int                             sync_top, sync_bottom;
  int                             dirty_top, dirty_bottom;
  char                            toast[128];
  uint64_t                        toast_until;
  int                             blanked;
};

#define BRIGHTNESS_MIN 16
#define BRIGHTNESS_MAX 255
#define BACKLIGHT_PATH HELLO_BACKLIGHT_PATH
enum { FONT_SCALE = 2, FONT_ADVANCE = 12, FONT_HEIGHT = 24 };
int font_draw_text(struct ui *ui, int x, int y, const char *text, u32 color);
int font_text_width(const char *text);
JSValue js_rect(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

u32 pack_color(const struct fb_var_screeninfo *vi, u32 r, u32 g, u32 b);
void ui_copy_rows(const struct ui *ui, unsigned char *to, const unsigned char *from, int top, int bottom);
void ui_rect(struct ui *ui, int x, int y, int w, int h, u32 color);
void ui_text_at(struct ui *ui, int x, int y, const char *text, u32 color);
void ui_text(struct ui *ui, int y, const char *text, u32 color);
int save_screenshot(const struct ui *ui, const unsigned char *front);

struct framebuffer {
  int                      fd;
  struct fb_var_screeninfo mode;
  unsigned char           *pixels;
  u32                      stride, bytes;
};

void framebuffer_test_quickjs(void);
void setup_framebuffer(struct framebuffer *display);
JSValue js_text(JSContext *, JSValueConst, int, JSValueConst *);
JSValue js_key_text(JSContext *, JSValueConst, int, JSValueConst *);

#endif
