#include "framebuffer.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb_image_write.h"

#define SCREENSHOTS "/home/Screenshots"

static unsigned char channel(u32 pixel, struct fb_bitfield field) {
  if (!field.length || field.length > 16 || field.offset + field.length > 32) return 0;
  u32 max = (1u << field.length) - 1;
  return ((pixel >> field.offset) & max) * 255 / max;
}

static void write_png(void *context, void *data, int size) {
  fwrite(data, 1, size, context);
}

int save_screenshot(const struct ui *ui, const unsigned char *front) {
  const struct fb_var_screeninfo *mode = ui->mode;
  struct timespec now;
  struct tm local;
  char date[32], path[128], temporary[] = SCREENSHOTS "/.capture-XXXXXX";
  if (mkdir(SCREENSHOTS, 0755) < 0 && errno != EEXIST) return 0;
  if (clock_gettime(CLOCK_REALTIME, &now) < 0 || !localtime_r(&now.tv_sec, &local) ||
      !strftime(date, sizeof(date), "%Y-%m-%d_%H-%M-%S", &local)) return 0;
  snprintf(path, sizeof(path), SCREENSHOTS "/%s-%09ld.png", date, now.tv_nsec);

  unsigned char *rgb = malloc((size_t)mode->xres * mode->yres * 3);
  if (!rgb) return 0;
  unsigned char *out = rgb;
  for (u32 y = 0; y < mode->yres; y++) {
    const u32 *row = (const u32 *)(front + y * ui->stride);
    for (u32 x = 0; x < mode->xres; x++) {
      *out++ = channel(row[x], mode->red);
      *out++ = channel(row[x], mode->green);
      *out++ = channel(row[x], mode->blue);
    }
  }

  int fd = mkstemp(temporary);
  FILE *file = fd >= 0 ? fdopen(fd, "wb") : NULL;
  int saved = 0;
  if (file) {
    saved = stbi_write_png_to_func(write_png, file, mode->xres, mode->yres, 3, rgb, mode->xres * 3);
    saved = saved && !ferror(file) && fflush(file) == 0 && fsync(fd) == 0;
    if (fclose(file) != 0) saved = 0;
    if (saved) saved = rename(temporary, path) == 0;
  } else if (fd >= 0) {
    close(fd);
  }
  if (fd >= 0 && !saved) unlink(temporary);
  free(rgb);
  return saved;
}
