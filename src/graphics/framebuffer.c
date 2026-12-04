#include "framebuffer.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static u32 pack_chan(u32 val8, u32 offset, u32 length) {
  u32 v;
  if (length == 0) return 0;
  if (length >= 8) {
    v = val8 & 0xFF;
  } else {
    v = (val8 >> (8 - length)) & ((1u << length) - 1);
  }
  return (v << offset);
}

u32 pack_color(const struct fb_var_screeninfo *vi, u32 r, u32 g, u32 b) {
  return pack_chan(r, vi->red.offset, vi->red.length) | pack_chan(g, vi->green.offset, vi->green.length) | pack_chan(b, vi->blue.offset, vi->blue.length);
}

/* Interface local do init: framebuffer de 32 bits e letras bitmap 5x7. */

void ui_copy_rows(const struct ui *ui, unsigned char *to, const unsigned char *from, int top, int bottom) {
  if (bottom <= top) return;
  size_t offset = (size_t)top * ui->stride;
  memcpy(to + offset, from + offset, (size_t)(bottom - top) * ui->stride);
}

static const unsigned char letters[26][7] = {
  {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14}, {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16}, {14, 17, 16, 23, 17, 17, 15},
  {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14},      {7, 2, 2, 2, 18, 18, 12},     {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31}, {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17},
  {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17}, {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
  {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},  {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},
};

static const unsigned char digits[10][7] = {
  {14, 17, 19, 21, 25, 17, 14},
  {4, 12, 4, 4, 4, 4, 14},
  {14, 17, 1, 2, 4, 8, 31},
  {30, 1, 1, 14, 1, 1, 30},
  {2, 6, 10, 18, 31, 2, 2},
  {31, 16, 16, 30, 1, 1, 30},
  {14, 16, 16, 30, 17, 17, 14},
  {31, 1, 2, 4, 8, 8, 8},
  {14, 17, 17, 14, 17, 17, 14},
  {14, 17, 17, 15, 1, 1, 14},
};

static const unsigned char lowercase[26][7] = {
  {0, 0, 14, 1, 15, 17, 15},    {16, 16, 22, 25, 17, 17, 30}, {0, 0, 14, 16, 16, 17, 14}, {1, 1, 13, 19, 17, 17, 15},   {0, 0, 14, 17, 31, 16, 14}, {6, 9, 8, 28, 8, 8, 8},     {0, 0, 15, 17, 15, 1, 14},
  {16, 16, 22, 25, 17, 17, 17}, {4, 0, 12, 4, 4, 4, 14},      {2, 0, 6, 2, 2, 18, 12},    {16, 16, 18, 20, 24, 20, 18}, {12, 4, 4, 4, 4, 4, 14},    {0, 0, 26, 21, 21, 17, 17}, {0, 0, 22, 25, 17, 17, 17},
  {0, 0, 14, 17, 17, 17, 14},   {0, 0, 30, 17, 30, 16, 16},   {0, 0, 15, 17, 15, 1, 1},   {0, 0, 22, 25, 16, 16, 16},   {0, 0, 15, 16, 14, 1, 30},  {8, 8, 28, 8, 8, 9, 6},     {0, 0, 17, 17, 17, 19, 13},
  {0, 0, 17, 17, 17, 10, 4},    {0, 0, 17, 17, 21, 21, 10},   {0, 0, 17, 10, 4, 10, 17},  {0, 0, 17, 17, 15, 1, 14},    {0, 0, 31, 2, 4, 8, 31},
};

void ui_rect(struct ui *ui, int x, int y, int w, int h, u32 color) {
  int right = x + w, bottom = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (right > (int)ui->mode->xres) right = ui->mode->xres;
  if (bottom > (int)ui->mode->yres) bottom = ui->mode->yres;
  if (right <= x || bottom <= y) return;
  if (ui->copy_from) {
    ui_copy_rows(ui, ui->pixels, ui->copy_from, ui->sync_top, ui->sync_bottom);
    ui->copy_from = NULL;
  }
  if (y < ui->dirty_top) ui->dirty_top = y;
  if (bottom > ui->dirty_bottom) ui->dirty_bottom = bottom;
  for (int row = y; row < bottom; row++) {
    u32 *pixels = (u32 *)(ui->pixels + row * ui->stride);
    for (int col = x; col < right; col++) pixels[col] = color;
  }
}



static const unsigned char symbols['~' - '!' + 1][7] = {
  ['-' - '!'] = {0, 0, 0, 31, 0, 0, 0},
  ['_' - '!'] = {0, 0, 0, 0, 0, 0, 31},
  ['.' - '!'] = {0, 0, 0, 0, 0, 0, 4},
  [':' - '!'] = {0, 4, 4, 0, 4, 4, 0},
  ['/' - '!'] = {1, 1, 2, 4, 8, 16, 16},
  ['=' - '!'] = {0, 0, 31, 0, 31, 0, 0},
  ['&' - '!'] = {12, 18, 20, 8, 21, 18, 13},
  ['[' - '!'] = {14, 8, 8, 8, 8, 8, 14},
  [']' - '!'] = {14, 2, 2, 2, 2, 2, 14},
  [',' - '!'] = {0, 0, 0, 0, 0, 4, 8},
  [';' - '!'] = {0, 4, 4, 0, 0, 4, 8},
  ['~' - '!'] = {0, 0, 0, 9, 22, 0, 0},
  ['"' - '!'] = {10, 10, 10, 0, 0, 0, 0},
  ['{' - '!'] = {6, 4, 4, 8, 4, 4, 6},
  ['}' - '!'] = {12, 4, 4, 2, 4, 4, 12},
  ['<' - '!'] = {1, 2, 4, 8, 4, 2, 1},
  ['>' - '!'] = {16, 8, 4, 2, 4, 8, 16},
  ['%' - '!'] = {25, 26, 2, 4, 8, 11, 19},
  ['?' - '!'] = {14, 17, 2, 4, 4, 0, 4},
  ['!' - '!'] = {4, 4, 4, 4, 4, 0, 4},
  ['@' - '!'] = {14, 17, 23, 21, 23, 16, 14},
  ['#' - '!'] = {10, 31, 10, 10, 31, 10, 0},
  ['+' - '!'] = {0, 4, 4, 31, 4, 4, 0},
  ['*' - '!'] = {0, 21, 14, 31, 14, 21, 0},
  ['\\' - '!'] = {16, 16, 8, 4, 2, 1, 1},
  ['|' - '!'] = {4, 4, 4, 4, 4, 4, 4},
  ['$' - '!'] = {4, 15, 20, 14, 5, 30, 4},
  ['\'' - '!'] = {4, 4, 8, 0, 0, 0, 0},
  ['`' - '!'] = {8, 4, 2, 0, 0, 0, 0},
  ['^' - '!'] = {4, 10, 17, 0, 0, 0, 0},
  ['(' - '!'] = {2, 4, 8, 8, 8, 4, 2},
  [')' - '!'] = {8, 4, 2, 2, 2, 4, 8},
};

void ui_text_at(struct ui *ui, int x, int y, const char *text, u32 color) {
  if (font_draw_text(ui, x, y, text, color)) return;
  const int scale = FONT_SCALE;
  for (; *text; text++, x += FONT_ADVANCE) {
    int                  c     = *text;
    const unsigned char *glyph;
    if (c >= 'A' && c <= 'Z') glyph = letters[c - 'A'];
    else if (c >= 'a' && c <= 'z') glyph = lowercase[c - 'a'];
    else if (c >= '0' && c <= '9') glyph = digits[c - '0'];
    else if (c >= '!' && c <= '~') glyph = symbols[c - '!'];
    else continue;
    for (int row = 0; row < 7; row++)
      for (int col = 0; col < 5; col++)
        if (glyph[row] & (16 >> col)) ui_rect(ui, x + col * scale, y + row * scale, scale, scale, color);
  }
}

void ui_text(struct ui *ui, int y, const char *text, u32 color) {
  int x = ((int)ui->mode->xres - font_text_width(text)) / 2;
  ui_text_at(ui, x < 0 ? 0 : x, y, text, color);
}

JSValue js_rect(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int32_t args[5];

  // Converte os argumentos para inteiros, retornando exceção se algum argumento for inválido
  for (int i = 0; i < 5; i++) {
    if (i >= argc || JS_ToInt32(ctx, &args[i], argv[i])) {
      return JS_EXCEPTION;
    }
  }

  struct ui *menu  = JS_GetContextOpaque(ctx);
  u32        color = args[4];

  // Desenha o retângulo na interface do usuário se as coordenadas forem válidas e estiverem dentro do intervalo permitido
  if (args[0] >= 0 && args[1] >= 0 && args[2] >= 0 && args[3] >= 0 && args[0] <= 4096 && args[1] <= 4096 && args[2] <= 4096 && args[3] <= 4096) {
    ui_rect(menu, args[0], args[1], args[2], args[3], pack_color(menu->mode, color >> 16, (color >> 8) & 255, color & 255));
  }
  return JS_UNDEFINED;
}

JSValue js_text(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int32_t  y;
  uint32_t color;

  // Verifica se o número de argumentos é suficiente e
  if (argc < 3) {
    return JS_ThrowTypeError(ctx, "text requires three arguments");
  }

  // Converte os argumentos para os tipos corretos
  if (JS_ToInt32(ctx, &y, argv[0]) || JS_ToUint32(ctx, &color, argv[2])) {
    return JS_EXCEPTION;
  }

  // Converte o segundo argumento para uma string
  const char *label = JS_ToCString(ctx, argv[1]);

  // Verifica se a conversão para string foi bem-sucedida
  if (!label) {
    return JS_EXCEPTION;
  }

  // Obtém o contexto da interface do usuário
  struct ui *menu = JS_GetContextOpaque(ctx);

  // Desenha o texto na posição especificada se as coordenadas forem válidas e o rótulo tiver tamanho aceitável
  if (y >= 0 && y <= 4096 && strlen(label) <= 128) {
    ui_text(menu, y, label, pack_color(menu->mode, color >> 16, (color >> 8) & 255, color & 255));
  }

  // Libera a string alocada para o rótulo e retorna indefinido
  JS_FreeCString(ctx, label);
  return JS_UNDEFINED;
}

JSValue js_key_text(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int32_t  x, y;
  uint32_t color;

  // Se o número de argumentos não for quatro, lança um erro de tipo
  if (argc != 4) {
    return JS_ThrowTypeError(ctx, "keyText requires four arguments");
  }

  // Converte os argumentos para os tipos corretos
  if (JS_ToInt32(ctx, &x, argv[0]) || JS_ToInt32(ctx, &y, argv[1]) || JS_ToUint32(ctx, &color, argv[3])) {
    return JS_EXCEPTION;
  }

  // Converte o terceiro argumento para uma string
  const char *label = JS_ToCString(ctx, argv[2]);

  // Verifica se a conversão para string foi bem-sucedida
  if (!label) {
    return JS_EXCEPTION;
  }

  // Obtém o contexto da interface do usuário
  struct ui *menu = JS_GetContextOpaque(ctx);

  // Desenha o texto na posição especificada se as coordenadas forem válidas e o rótulo tiver exatamente um caractere
  if (x >= 0 && y >= 0 && x <= 4096 && y <= 4096 && font_text_width(label) == FONT_ADVANCE) {
    ui_text_at(menu, x, y, label, pack_color(menu->mode, color >> 16, (color >> 8) & 255, color & 255));
  }

  // Libera a string alocada para o rótulo
  JS_FreeCString(ctx, label);
  return JS_UNDEFINED;
}

static const char *quickjs_status = "QUICKJS ERROR";

void framebuffer_test_quickjs(void) {
  static const char script[] = "[1, 2, 3].map(n => n * n).reduce((a, b) => a + b)";
  JSRuntime        *runtime  = JS_NewRuntime();
  if (!runtime) {
    klog("HELLO_INIT: could not create QuickJS runtime\n");
    return;
  }
  JSContext *context = JS_NewContext(runtime);
  if (context) {
    JSValue result = JS_Eval(context, script, sizeof(script) - 1, "hello.js", JS_EVAL_TYPE_GLOBAL);
    int32_t value;
    if (!JS_IsException(result) && JS_ToInt32(context, &value, result) == 0 && value == 14) {
      quickjs_status = "QUICKJS OK";
      klog("HELLO_INIT: QuickJS evaluated hello.js = 14\n");
    } else {
      klog("HELLO_INIT: QuickJS self-test failed\n");
    }
    JS_FreeValue(context, result);
    JS_FreeContext(context);
  } else {
    klog("HELLO_INIT: could not create QuickJS context\n");
  }
  JS_FreeRuntime(runtime);
}


void setup_framebuffer(struct framebuffer *display) {
  int fb = (int)open("/dev/fb0", O_RDWR, 0);
  if (fb < 0) {
    klog("HELLO_INIT: ERROR /dev/fb0 not found. Spinning.\r\n");
    sleep_forever();
  }

  static struct fb_var_screeninfo vi;
  static struct fb_fix_screeninfo fi;
  memset(&vi, 0, sizeof(vi));
  memset(&fi, 0, sizeof(fi));

  ioctl(fb, FBIOGET_VSCREENINFO, &vi);
  ioctl(fb, FBIOGET_FSCREENINFO, &fi);

  /* Fallback do perfil quando o kernel não informa a resolução. */
  if (vi.xres == 0 || vi.yres == 0) {
    vi.xres           = HELLO_FB_WIDTH;
    vi.yres           = HELLO_FB_HEIGHT;
    vi.bits_per_pixel = 32;
    vi.red.offset     = 0;
    vi.red.length     = 8;
    vi.green.offset   = 8;
    vi.green.length   = 8;
    vi.blue.offset    = 16;
    vi.blue.length    = 8;
    fi.line_length    = HELLO_FB_WIDTH * 4;
  }
  if (vi.bits_per_pixel == 0) {
    vi.bits_per_pixel = 32;
  }
  if (fi.line_length == 0) {
    fi.line_length = vi.xres * (vi.bits_per_pixel >> 3);
  }

  u32 line = fi.line_length;
  u32 xres = vi.xres;
  u32 yres = vi.yres;

  /* ================= Ordem identica ao TWRP ================= */

  unsigned long smem = fi.smem_len;
  if (smem == 0) smem = (unsigned long)line * yres * 2;
  klog_hex("HELLO_INIT: smem_len=0x", smem);
  klog_hex("HELLO_INIT: line_length=0x", (unsigned long)line);

  /* (1) Mapeia a memoria do framebuffer ANTES de PUT/blank */
  void *map = mmap(NULL, smem, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
  klog_hex("HELLO_INIT: mmap framebuffer = ", (unsigned long)map);
  if (map == MAP_FAILED) {
    klog("HELLO_INIT: mmap failed\r\n");
    sleep_forever();
  }

  /* (2) Reprograma geometria: double buffer, yoffset=0 (nao mexe em activate)
   */
  vi.yres_virtual = yres * 2;
  vi.yoffset      = 0;
  {
    long rp = ioctl(fb, FBIOPUT_VSCREENINFO, &vi);
    if (rp < 0) { /* fallback: single buffer */
      vi.yres_virtual = yres;
      rp              = ioctl(fb, FBIOPUT_VSCREENINFO, &vi);
    }
    klog_status("HELLO_INIT: FBIOPUT(y0)", rp);
  }

  /* (3) Liga o painel */
  write_str_file(BACKLIGHT_PATH, "255");
  {
    long rb1 = ioctl(fb, FBIOBLANK, FB_BLANK_POWERDOWN);
    sleep_ms50();
    long rb2 = ioctl(fb, FBIOBLANK, FB_BLANK_UNBLANK);
    sleep_ms50();
    klog_status("HELLO_INIT: FBIOBLANK down", rb1);
    klog_status("HELLO_INIT: FBIOBLANK up", rb2);
  }

  /* (4) Preenche TODA a memoria (todos os buffers) com as faixas */
  {
    u32 cx       = xres >> 1;
    u32 cy       = yres >> 1;
    u32 sx0      = (cx > 100) ? cx - 100 : 0;
    u32 sx1      = (cx + 100 < xres) ? cx + 100 : xres;
    u32 sy0      = (cy > 100) ? cy - 100 : 0;
    u32 sy1      = (cy + 100 < yres) ? cy + 100 : yres;
    u32 px_white = pack_color(&vi, 255, 255, 255);

    u32 npx = line >> 2; /* 32bpp: preenche stride inteiro (736 px) */
    if (npx > 2048) npx = 2048;

    unsigned char *base = (unsigned char *)map;
    unsigned long  off  = 0;
    u32            yy   = 0;
    klog("HELLO_INIT: framebuffer fill start\r\n");
    while (off + line <= smem) {
      u32 px;
      u32 quarter = yres >> 2;
      if (yy < quarter)
        px = pack_color(&vi, 255, 0, 0); /* vermelho */
      else if (yy < quarter * 2)
        px = pack_color(&vi, 0, 255, 0); /* verde    */
      else if (yy < quarter * 3)
        px = pack_color(&vi, 0, 0, 255); /* azul     */
      else
        px = pack_color(&vi, 255, 255, 255); /* branco   */

      u32 *dst = (u32 *)(base + off);
      u32  x;
      for (x = 0; x < npx; x++) dst[x] = px;

      /* quadrado branco central (repete em cada buffer) */
      if (yy >= sy0 && yy < sy1) {
        u32 xa = sx0;
        u32 xb = sx1;
        if (xb > npx) xb = npx;
        for (x = xa; x < xb; x++) dst[x] = px_white;
      }

      off += line;
      yy++;
      if (yy >= yres) yy = 0;
    }
    klog("HELLO_INIT: framebuffer fill complete\r\n");
  }

  /* (5) Swap para o segundo buffer (ja preenchido) + pan */
  vi.yoffset = (vi.yres_virtual > yres) ? yres : 0;
  {
    long rp = ioctl(fb, FBIOPUT_VSCREENINFO, &vi);
    klog_status("HELLO_INIT: FBIOPUT(swap)", rp);
    long rpan = ioctl(fb, FBIOPAN_DISPLAY, &vi);
    klog_status("HELLO_INIT: FBIOPAN", rpan);
  }

  write_str_file(BACKLIGHT_PATH, "255");
  klog("HELLO_INIT: framebuffer filled. Done.\r\n");

  display->fd     = fb;
  display->pixels = (unsigned char *)map;
  display->stride = line;
  display->bytes  = smem;
}
