#include "images.h"
#include "graphics/framebuffer.h"
#include "storage/files.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <sys/resource.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
/* The decoder has one thread; avoid GCC's Android TLS emulation in the musl build. */
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 12000
#include "stb_image.h"

#define IMAGE_TOP 60
#define IMAGE_BOTTOM_MARGIN 76
#define IMAGE_MAX_EDGE 1600
#define IMAGE_MAX_FILE_SIZE (32 * 1024 * 1024)
#define APP_ICON_EDGE 32

int decode_app_icon_png(const unsigned char *encoded, size_t encoded_size, unsigned char *rgba, size_t rgba_capacity) {
  const size_t required = APP_ICON_EDGE * APP_ICON_EDGE * 4;
  if (!encoded || !encoded_size || encoded_size > 128 * 1024 || !rgba || rgba_capacity < required) return 0;
  int width, height, channels;
  unsigned char *pixels = stbi_load_from_memory(encoded, (int)encoded_size, &width, &height, &channels, 4);
  if (!pixels) return 0;
  int valid = width == APP_ICON_EDGE && height == APP_ICON_EDGE;
  if (valid) memcpy(rgba, pixels, required);
  stbi_image_free(pixels);
  return valid;
}

struct image_dimensions {
  int width, height;
};

/* One decode at a time. The UI owns the slot except while state is 1. */
static struct {
  int            fd, edge, width, height;
  unsigned       id;
  unsigned char *pixels;
} image_job;
static atomic_int image_state;

/* The decoder runs outside PID 1. A failed or stalled decode only loses the preview. */
int image_decode_main(const char *argument) {
  char *end;
  long  edge = strtol(argument, &end, 10);
  if (*end || edge < 32 || edge > IMAGE_MAX_EDGE) return 1;

  const struct rlimit memory = {256 * 1024 * 1024, 256 * 1024 * 1024};
  if (setrlimit(RLIMIT_AS, &memory) < 0) return 1;
  alarm(12);

  struct stat info;
  if (fstat(STDIN_FILENO, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > IMAGE_MAX_FILE_SIZE) return 1;
  int width, height, channels;
  if (!stbi_info_from_file(stdin, &width, &height, &channels) || width <= 0 || height <= 0 || (uint64_t)width * height > 24000000) return 1;
  unsigned char *pixels = stbi_load_from_file(stdin, &width, &height, &channels, 4);
  if (!pixels) return 1;

  int                     longest = width > height ? width : height;
  struct image_dimensions preview = {width, height};
  if (longest > edge) {
    preview.width  = (width * edge + longest / 2) / longest;
    preview.height = (height * edge + longest / 2) / longest;
    if (!preview.width) preview.width = 1;
    if (!preview.height) preview.height = 1;
  }
  int           ok = fwrite(&preview, sizeof(preview), 1, stdout) == 1;
  unsigned char row[IMAGE_MAX_EDGE * 4];
  for (int y = 0; ok && y < preview.height; y++) {
    const unsigned char *source = pixels + (size_t)(y * height / preview.height) * width * 4;
    for (int x = 0; x < preview.width; x++) memcpy(row + x * 4, source + (x * width / preview.width) * 4, 4);
    ok = fwrite(row, 4, preview.width, stdout) == (size_t)preview.width;
  }
  stbi_image_free(pixels);
  return ok && fflush(stdout) == 0 ? 0 : 1;
}

static void *decode_image(void *unused) {
  int   descriptors[2];
  pid_t child = -1;
  if (pipe2(descriptors, O_CLOEXEC) < 0) {
    close(image_job.fd);
    atomic_store(&image_state, 2);
    return NULL;
  }
  posix_spawn_file_actions_t actions;
  if (posix_spawn_file_actions_init(&actions) == 0) {
    char edge[16];
    snprintf(edge, sizeof(edge), "%d", image_job.edge);
    char *args[] = {"/init", "--decode-image", edge, NULL};
    char *env[]  = {NULL};
    if (posix_spawn_file_actions_adddup2(&actions, image_job.fd, STDIN_FILENO) == 0 && posix_spawn_file_actions_adddup2(&actions, descriptors[1], STDOUT_FILENO) == 0 &&
        posix_spawn(&child, args[0], &actions, NULL, args, env) != 0)
      child = -1;
    posix_spawn_file_actions_destroy(&actions);
  }
  close(image_job.fd);
  close(descriptors[1]);
  FILE                   *output = child > 0 ? fdopen(descriptors[0], "rb") : NULL;
  struct image_dimensions preview;
  unsigned char          *pixels   = NULL;
  int                     complete = 0;
  if (output && fread(&preview, sizeof(preview), 1, output) == 1 && preview.width > 0 && preview.height > 0 && preview.width <= image_job.edge && preview.height <= image_job.edge) {
    size_t size = (size_t)preview.width * preview.height * 4;
    pixels      = malloc(size);
    complete    = pixels && fread(pixels, 1, size, output) == size;
  }
  if (output)
    fclose(output);
  else
    close(descriptors[0]);
  if (child > 0) {
    int   status;
    pid_t waited;
    do {
      waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (complete && waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
      image_job.width  = preview.width;
      image_job.height = preview.height;
      image_job.pixels = pixels;
      pixels           = NULL;
    } else if (waited == child && WIFSIGNALED(status)) {
      klog_hex("HELLO_INIT: image decoder signal = ", WTERMSIG(status));
    }
  }
  free(pixels);
  atomic_store(&image_state, 2);
  return NULL;
}

static JSValue js_image_start(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc != 3) return JS_FALSE;
  int32_t edge;
  if (JS_ToInt32(ctx, &edge, argv[2])) return JS_EXCEPTION;
  if (edge < 32 || edge > IMAGE_MAX_EDGE) return JS_FALSE;
  if (atomic_load(&image_state) == 1) return JS_NULL;
  size_t      path_len, name_len;
  const char *path = JS_ToCStringLen(ctx, &path_len, argv[0]);
  if (!path) return JS_EXCEPTION;
  const char *name = JS_ToCStringLen(ctx, &name_len, argv[1]);
  int         fd   = -1;
  if (name && strlen(name) == name_len && file_component(name) && path_len <= 1024 && strlen(path) == path_len) {
    int dir = files_directory(path);
    if (dir >= 0) {
      fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
      close(dir);
    }
  }
  JS_FreeCString(ctx, path);
  if (!name) return JS_EXCEPTION;
  JS_FreeCString(ctx, name);
  if (fd < 0) return JS_FALSE;
  struct stat info;
  if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > IMAGE_MAX_FILE_SIZE) {
    close(fd);
    return JS_FALSE;
  }
  free(image_job.pixels);
  image_job.pixels = NULL;
  image_job.fd     = fd;
  image_job.edge   = edge;
  if (++image_job.id == 0) ++image_job.id;
  atomic_store(&image_state, 1);
  pthread_t worker;
  if (pthread_create(&worker, NULL, decode_image, NULL)) {
    close(fd);
    atomic_store(&image_state, 0);
    return JS_FALSE;
  }
  pthread_detach(worker);
  return JS_NewUint32(ctx, image_job.id);
}

static void release_image_pixels(JSRuntime *rt, void *opaque, void *pixels) {
  free(pixels);
}

static JSValue js_image_result(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  uint32_t id;
  if (argc != 1 || JS_ToUint32(ctx, &id, argv[0])) return JS_FALSE;
  int state = atomic_load(&image_state);
  if (id != image_job.id || !state) return JS_FALSE;
  if (state == 1) return JS_NULL;
  atomic_store(&image_state, 0);
  if (!image_job.pixels) return JS_FALSE;
  unsigned char *pixels = image_job.pixels;
  image_job.pixels      = NULL;
  JSValue data          = JS_NewArrayBuffer(ctx, pixels, (size_t)image_job.width * image_job.height * 4, release_image_pixels, NULL, 0);
  if (JS_IsException(data)) {
    free(pixels);
    return data;
  }
  JSValue result = JS_NewObject(ctx);
  if (JS_IsException(result)) {
    JS_FreeValue(ctx, data);
    return result;
  }
  JS_SetPropertyStr(ctx, result, "pixels", data);
  JS_SetPropertyStr(ctx, result, "width", JS_NewInt32(ctx, image_job.width));
  JS_SetPropertyStr(ctx, result, "height", JS_NewInt32(ctx, image_job.height));
  return result;
}

JSValue js_image_draw(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc != 7) return JS_FALSE;
  int32_t args[6];
  for (int i = 0; i < 6; i++)
    if (JS_ToInt32(ctx, &args[i], argv[i + 1])) return JS_EXCEPTION;
  int sw = args[0], sh = args[1], x = args[2], y = args[3], w = args[4], h = args[5];
  if (sw <= 0 || sh <= 0 || sw > IMAGE_MAX_EDGE || sh > IMAGE_MAX_EDGE || w <= 0 || h <= 0 || w > 8192 || h > 8192 || x < -8192 || x > 8192 || y < -8192 || y > 8192) return JS_FALSE;
  size_t               length;
  const unsigned char *pixels = JS_GetArrayBuffer(ctx, &length, argv[0]);
  if (!pixels) return JS_EXCEPTION;
  if (length != (size_t)sw * sh * 4) return JS_FALSE;
  struct ui *menu  = JS_GetContextOpaque(ctx);
  int        left  = x < 0 ? 0 : x;
  int        top   = y < IMAGE_TOP ? IMAGE_TOP : y;
  int        right = x + w, bottom = y + h;
  if (right > (int)menu->mode->xres) right = menu->mode->xres;
  int limit = (int)menu->mode->yres - IMAGE_BOTTOM_MARGIN;
  if (bottom > limit) bottom = limit;
  if (left >= right || top >= bottom) return JS_FALSE;
  ui_rect(menu, left, top, right - left, bottom - top, 0);
  /* Calcula o escalonamento horizontal uma vez, em vez de dividir por pixel. */
  uint16_t columns[8192];
  for (int col = left; col < right; col++) columns[col - left] = ((col - x) * sw / w) * 4;
  u32 red[256], green[256], blue[256];
  for (unsigned i = 0; i < 256; i++) {
    red[i] = pack_color(menu->mode, i, 0, 0);
    green[i] = pack_color(menu->mode, 0, i, 0);
    blue[i] = pack_color(menu->mode, 0, 0, i);
  }
  for (int row = top; row < bottom; row++) {
    u32                 *dst = (u32 *)(menu->pixels + row * menu->stride);
    const unsigned char *src = pixels + (size_t)((row - y) * sh / h) * sw * 4;
    for (int col = left; col < right; col++) {
      const unsigned char *p = src + columns[col - left];
      if (p[3] == 255) {
        dst[col] = red[p[0]] | green[p[1]] | blue[p[2]];
        continue;
      }
      int                  alpha = p[3], inverse = 255 - alpha;
      dst[col] = pack_color(menu->mode, (p[0] * alpha + 32 * inverse) / 255, (p[1] * alpha + 39 * inverse) / 255, (p[2] * alpha + 51 * inverse) / 255);
    }
  }
  return JS_TRUE;
}

JSValue js_gallery_list(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc != 1) return JS_NULL;
  JSValue operation = JS_NewString(ctx, "list");
  if (JS_IsException(operation)) return operation;
  JSValueConst args[] = {operation, argv[0]};
  JSValue      result = js_files(ctx, self, 2, args);
  JS_FreeValue(ctx, operation);
  return result;
}

void bind_image_viewer(JSContext *ctx, JSValue global) {

  static const char script[] = {
#include "image_viewer_js.inc"
  };
  JS_SetPropertyStr(ctx, global, "imageStart", JS_NewCFunction(ctx, js_image_start, "imageStart", 3));
  JS_SetPropertyStr(ctx, global, "imageResult", JS_NewCFunction(ctx, js_image_result, "imageResult", 1));
  JS_SetPropertyStr(ctx, global, "imageDraw", JS_NewCFunction(ctx, js_image_draw, "imageDraw", 7));
  JSValue result = JS_Eval(ctx, script, sizeof(script) - 1, "image-viewer.js", JS_EVAL_TYPE_GLOBAL);

  if (JS_IsException(result)) {
    log_js_error(ctx);
  }
  JS_FreeValue(ctx, result);
}
