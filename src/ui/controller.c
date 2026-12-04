#include "controller.h"
#include "graphics/images.h"
#include "network/wifi.h"
#include "runtime/apps.h"
#include "runtime/native-modules.h"
#include "storage/files.h"
#include "system/cpu.h"
#include "system/date-time.h"
#include "system/monitor.h"
#include "system/power.h"
#include "system/settings.h"
#include "system/touch-metrics.h"
#include "usb/serial.h"
#include "usb/storage.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

struct touch_event {
  long seconds, microseconds;
  u16  type, code;
  s32  value;
};

struct axis_info {
  s32 value, minimum, maximum, fuzz, flat, resolution;
};

#define EV_SYN 0
#define EV_ABS 3
#define SYN_REPORT 0
#define SYN_DROPPED 3
#define ABS_MT_SLOT 0x2f
#define ABS_MT_POSITION_X 0x35
#define ABS_MT_POSITION_Y 0x36
#define ABS_MT_TRACKING_ID 0x39
#define EVIOCGABS(axis) (0x80184540u + (axis))

static int open_touch(struct axis_info *x, struct axis_info *y) {
  char             path[] = "/dev/input/event00";
  struct axis_info slots;

  for (int index = 0; index < 32; index++) {
    int tens = index >= 30 ? 3 : index >= 20 ? 2 : index >= 10 ? 1 : 0;
    path[16] = '0' + (tens ? tens : index);
    path[17] = tens ? '0' + index - tens * 10 : '\0';
    int fd   = open(path, 0, 0);
    if (fd < 0) continue;
    if (ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &slots) == 0 && ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), x) == 0 && ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), y) == 0 && x->maximum > x->minimum && y->maximum > y->minimum) {
      klog_hex("HELLO_INIT: touch event index = ", index);
      return fd;
    }
    close(fd);
  }
  return -1;
}

static int screen_coordinate(s32 value, const struct axis_info *axis, u32 size) {
  if (value <= axis->minimum) return 0;
  if (value >= axis->maximum) return size - 1;

  unsigned long long numerator = ((unsigned long long)((long long)value - axis->minimum)) * (size - 1);
  u32                range     = (long long)axis->maximum - axis->minimum;
  int                pixel     = 0;

  while (numerator >= range) {
    numerator -= range;
    pixel++;
  }
  return pixel;
}

static JSValue js_monotonic(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  struct timespec now = {0};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return JS_NewFloat64(ctx, now.tv_sec * 1000.0 + now.tv_nsec / 1000000.0);
}

static JSValue js_blank(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int     off        = argc && JS_ToBool(ctx, argv[0]);
  int32_t brightness = 0;
  if (!off && (argc < 2 || JS_ToInt32(ctx, &brightness, argv[1]))) return JS_ThrowTypeError(ctx, "brightness required");
  if (!off && (brightness < BRIGHTNESS_MIN || brightness > BRIGHTNESS_MAX)) return JS_FALSE;
  char decimal[4];
  snprintf(decimal, sizeof(decimal), "%d", (int)brightness);
  int changed = write_str_file(BACKLIGHT_PATH, decimal);
  if (changed) ((struct ui *)JS_GetContextOpaque(ctx))->blanked = off;
  return JS_NewBool(ctx, changed);
}

static void show_toast(struct ui *menu, const char *message) {
  snprintf(menu->toast, sizeof(menu->toast), "%s", message);
  menu->toast_until = monotonic_us() + 3000000;
}

static JSValue js_show_toast(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (!argc) return JS_UNDEFINED;
  const char *message = JS_ToCString(ctx, argv[0]);
  if (!message) return JS_EXCEPTION;
  show_toast(JS_GetContextOpaque(ctx), message);
  JS_FreeCString(ctx, message);
  return JS_UNDEFINED;
}

static JSValue js_brightness(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int32_t value;
  char    decimal[4];
  if (argc < 1 || JS_ToInt32(ctx, &value, argv[0])) return JS_EXCEPTION;
  if (value < BRIGHTNESS_MIN || value > BRIGHTNESS_MAX) return JS_FALSE;
  snprintf(decimal, sizeof(decimal), "%d", (int)value);
  return JS_NewBool(ctx, write_str_file(BACKLIGHT_PATH, decimal));
}

static JSValue js_power(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc < 1) return JS_UNDEFINED;
  const char *action = JS_ToCString(ctx, argv[0]);
  if (!action) return JS_EXCEPTION;
  const char   *target  = NULL;
  unsigned long command = 0;
  if (!strcmp(action, "reboot")) command = 0x01234567;
  if (!strcmp(action, "poweroff")) command = 0x4321fedc;
  if (!strcmp(action, "recovery")) {
    command = 0xa1b2c3d4;
    target  = "recovery";
  }
  JS_FreeCString(ctx, action);
  if (!command) return JS_UNDEFINED;
  sync();
  syscall(SYS_reboot, 0xfee1dead, 672274793, command, target);
  return JS_ThrowInternalError(ctx, "reboot failed: %s", strerror(errno));
}

static JSValue js_device_status(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  const char *paths[] = {"/sys/class/power_supply/battery/capacity", "/sys/class/power_supply/battery/temp"};
  const char *keys[]  = {"battery", "batteryTemp"};
  JSValue     result  = JS_NewObject(ctx);
  for (size_t i = 0; i < 2; i++) {
    FILE *file = fopen(paths[i], "r");
    if (!file) continue;
    int value;
    if (fscanf(file, "%d", &value) == 1 && (i == 0 ? value >= 0 && value <= 100 : value >= -400 && value <= 1200)) JS_SetPropertyStr(ctx, result, keys[i], JS_NewInt32(ctx, value));
    fclose(file);
  }
  power_property(ctx, result, "batteryStatus", BATTERY_SYSFS "status", 0);
  return result;
}

static int valid_timeout(int value) {
  return value == 0 || value == 15000 || value == 30000 || value == 60000 || value == 120000;
}

static JSValue js_display_settings(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  char buffer[64];
  int  timeout = 30000, brightness = BRIGHTNESS_MAX;
  if (argc == 2) {
    int32_t requested_timeout, requested_brightness;
    if (JS_ToInt32(ctx, &requested_timeout, argv[0]) || JS_ToInt32(ctx, &requested_brightness, argv[1])) return JS_EXCEPTION;
    if (!valid_timeout(requested_timeout) || requested_brightness < BRIGHTNESS_MIN || requested_brightness > BRIGHTNESS_MAX) return JS_FALSE;
    snprintf(buffer, sizeof(buffer), "%d %d\n", requested_timeout, requested_brightness);
    return JS_NewBool(ctx, settings_write("display", buffer));
  }
  int saved_timeout, saved_brightness;
  if (settings_read("display", buffer, sizeof(buffer)) && sscanf(buffer, "%d %d", &saved_timeout, &saved_brightness) == 2) {
    if (valid_timeout(saved_timeout)) timeout = saved_timeout;
    if (saved_brightness >= BRIGHTNESS_MIN && saved_brightness <= BRIGHTNESS_MAX) brightness = saved_brightness;
  }
  JSValue result = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, result, "timeout", JS_NewInt32(ctx, timeout));
  JS_SetPropertyStr(ctx, result, "brightness", JS_NewInt32(ctx, brightness));
  return result;
}

static JSValue js_battery_percentage_setting(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  const char *name = "battery-percentage";
  if (!argc) {
    char value[8];
    return JS_NewBool(ctx, !settings_read(name, value, sizeof(value)) || strcmp(value, "0"));
  }
  if (argc != 1 || !JS_IsBool(argv[0])) return JS_FALSE;
  return JS_NewBool(ctx, settings_write(name, JS_ToBool(ctx, argv[0]) ? "1" : "0"));
}

static atomic_int      ui_reload_requested;
static pthread_mutex_t ui_reload_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  ui_reload_done = PTHREAD_COND_INITIALIZER;
static int             ui_reload_result;

static JSValue js_reload_ui(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  pthread_mutex_lock(&ui_upload_lock);
  int staged = ui_upload != NULL;
  pthread_mutex_unlock(&ui_upload_lock);
  if (staged) atomic_store(&ui_reload_requested, 1);
  return JS_NewBool(ctx, staged);
}

int usb_apply_staged_ui(unsigned int timeout_ms) {
  pthread_mutex_lock(&ui_reload_lock);
  pthread_mutex_lock(&ui_upload_lock);
  int staged = ui_upload != NULL;
  pthread_mutex_unlock(&ui_upload_lock);
  if (!staged) {
    pthread_mutex_unlock(&ui_reload_lock);
    return -1;
  }

  struct timespec deadline;
  clock_gettime(CLOCK_REALTIME, &deadline);
  deadline.tv_sec += timeout_ms / 1000;
  deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
  if (deadline.tv_nsec >= 1000000000L) {
    deadline.tv_sec++;
    deadline.tv_nsec -= 1000000000L;
  }

  ui_reload_result = -1;
  atomic_store(&ui_reload_requested, 1);
  while (ui_reload_result < 0)
    if (pthread_cond_timedwait(&ui_reload_done, &ui_reload_lock, &deadline) == ETIMEDOUT) break;
  int result = ui_reload_result;
  pthread_mutex_unlock(&ui_reload_lock);
  return result;
}

static JSValue js_get_app_count(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  pthread_mutex_lock(&app_state.catalog_lock);
  int count = get_app_count();
  pthread_mutex_unlock(&app_state.catalog_lock);
  return JS_NewInt32(ctx, count);
}

static JSValue js_get_app(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  int index;
  if (argc != 1 || JS_ToInt32(ctx, &index, argv[0])) return JS_EXCEPTION;
  pthread_mutex_lock(&app_state.catalog_lock);
  app_manifest *found = get_app(index);
  app_manifest  snapshot;
  if (found) snapshot = *found;
  pthread_mutex_unlock(&app_state.catalog_lock);
  if (!found) return JS_NULL;
  const app_manifest *app = &snapshot;

  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "id", JS_NewString(ctx, app->id));
  JS_SetPropertyStr(ctx, obj, "name", JS_NewString(ctx, app->name));
  JS_SetPropertyStr(ctx, obj, "entry", JS_NewString(ctx, app->entry));
  JS_SetPropertyStr(ctx, obj, "icon", JS_NewString(ctx, app->icon));
  JS_SetPropertyStr(ctx, obj, "iconPixels",
                    app->icon_loaded ? JS_NewArrayBufferCopy(ctx, app->icon_rgba, sizeof(app->icon_rgba)) : JS_NULL);
  JS_SetPropertyStr(ctx, obj, "iconWidth", JS_NewInt32(ctx, app->icon_loaded ? 32 : 0));
  JS_SetPropertyStr(ctx, obj, "tileColor", app->tile_color_set ? JS_NewUint32(ctx, app->tile_color) : JS_NULL);
  JS_SetPropertyStr(ctx, obj, "loaded", JS_NewBool(ctx, app->loaded));
  return obj;
}

static JSValue js_run_app(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {

  if (argc < 1 || argc > 2) {
    return JS_FALSE;
  }

  uint32_t timeout = 30000;
  if (argc == 2 && JS_ToUint32(ctx, &timeout, argv[1])) {
    return JS_EXCEPTION;
  }

  const char *id = JS_ToCString(ctx, argv[0]);
  if (!id) {
    return JS_EXCEPTION;
  }

  app_manifest app = {0};
  pthread_mutex_lock(&app_state.catalog_lock);
  for (int i = 0; i < app_state.catalog_count; i++) {
    if (!strcmp(app_state.catalog[i].id, id)) {
      app = app_state.catalog[i];
      break;
    }
  }
  pthread_mutex_unlock(&app_state.catalog_lock);
  JS_FreeCString(ctx, id);
  if (!app.id[0] || !run_app(&app, JS_GetContextOpaque(ctx))) return JS_FALSE;
  app_state.current->last_activity = monotonic_us();
  app_state.current->timeout       = (uint64_t)timeout * 1000;
  return JS_TRUE;
}

static JSValue js_app_touch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  int phase, x, y;
  // Se for diferente de 3 argumentos, retorna exceção
  if (argc != 3) {
    return JS_EXCEPTION;
  }

  // Converte os argumentos para inteiros e verifica se houve erro na conversão
  if (JS_ToInt32(ctx, &phase, argv[0]) || JS_ToInt32(ctx, &x, argv[1]) || JS_ToInt32(ctx, &y, argv[2])) {
    return JS_EXCEPTION;
  }

  app_touch(phase, x, y);
  return JS_UNDEFINED;
}

static JSValue js_stop_app(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  stop_app();
  return JS_UNDEFINED;
}

static JSValue js_open_apps(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  return list_open_apps(ctx);
}

static JSValue js_close_app(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc != 1) return JS_FALSE;
  const char *id = JS_ToCString(ctx, argv[0]);
  if (!id) return JS_EXCEPTION;
  int closed = close_app(id);
  JS_FreeCString(ctx, id);
  return JS_NewBool(ctx, closed);
}

static JSValue load_ui(JSContext *ctx, struct ui *menu, const char *source, size_t length) {
  static const char script[] = {
#include "ui_js.inc"
  };
  JS_SetContextOpaque(ctx, menu);
  JSValue global = JS_GetGlobalObject(ctx);
  JS_SetPropertyStr(ctx, global, "homeFiles", JS_NewCFunction(ctx, js_files, "homeFiles", 2));
  JS_SetPropertyStr(ctx, global, "cpuProfile", JS_NewCFunction(ctx, js_cpu_profile, "cpuProfile", 1));
  JS_SetPropertyStr(ctx, global, "monitorSnapshot", JS_NewCFunction(ctx, js_monitor_snapshot, "monitorSnapshot", 1));
  JS_SetPropertyStr(ctx, global, "clockSync", JS_NewCFunction(ctx, js_clock_sync, "clockSync", 0));
  JS_SetPropertyStr(ctx, global, "clockState", JS_NewCFunction(ctx, js_clock_state, "clockState", 0));
  JS_SetPropertyStr(ctx, global, "setClock", JS_NewCFunction(ctx, js_set_clock, "setClock", 1));
  JS_SetPropertyStr(ctx, global, "reloadUI", JS_NewCFunction(ctx, js_reload_ui, "reloadUI", 0));
  JS_SetPropertyStr(ctx, global, "displaySettings", JS_NewCFunction(ctx, js_display_settings, "displaySettings", 2));
  JS_SetPropertyStr(ctx, global, "batteryPercentageSetting", JS_NewCFunction(ctx, js_battery_percentage_setting, "batteryPercentageSetting", 1));
  JS_SetPropertyStr(ctx, global, "deviceStatus", JS_NewCFunction(ctx, js_device_status, "deviceStatus", 0));
  JS_SetPropertyStr(ctx, global, "powerDetails", JS_NewCFunction(ctx, js_power_details, "powerDetails", 0));
  JS_SetPropertyStr(ctx, global, "rect", JS_NewCFunction(ctx, js_rect, "rect", 5));
  JS_SetPropertyStr(ctx, global, "text", JS_NewCFunction(ctx, js_text, "text", 3));
  JS_SetPropertyStr(ctx, global, "keyText", JS_NewCFunction(ctx, js_key_text, "keyText", 4));
  JS_SetPropertyStr(ctx, global, "setBrightness", JS_NewCFunction(ctx, js_brightness, "setBrightness", 1));
  JS_SetPropertyStr(ctx, global, "setScreenBlank", JS_NewCFunction(ctx, js_blank, "setScreenBlank", 2));
  JS_SetPropertyStr(ctx, global, "showToast", JS_NewCFunction(ctx, js_show_toast, "showToast", 1));
  JS_SetPropertyStr(ctx, global, "monotonicMs", JS_NewCFunction(ctx, js_monotonic, "monotonicMs", 0));
  JS_SetPropertyStr(ctx, global, "power", JS_NewCFunction(ctx, js_power, "power", 1));
  JS_SetPropertyStr(ctx, global, "wifiStatus", JS_NewCFunction(ctx, js_wifi_status, "wifiStatus", 0));
  JS_SetPropertyStr(ctx, global, "wifiScan", JS_NewCFunction(ctx, js_wifi_scan, "wifiScan", 0));
  JS_SetPropertyStr(ctx, global, "wifiResults", JS_NewCFunction(ctx, js_wifi_results, "wifiResults", 0));
  JS_SetPropertyStr(ctx, global, "wifiConnect", JS_NewCFunction(ctx, js_wifi_connect, "wifiConnect", 2));
  JS_SetPropertyStr(ctx, global, "wifiConnection", JS_NewCFunction(ctx, js_wifi_connection, "wifiConnection", 0));
  JS_SetPropertyStr(ctx, global, "wifiDetails", JS_NewCFunction(ctx, js_wifi_details, "wifiDetails", 0));
  JS_SetPropertyStr(ctx, global, "wifiControl", JS_NewCFunction(ctx, js_wifi_control, "wifiControl", 1));

  // Apps API
  JS_SetPropertyStr(ctx, global, "getAppCount", JS_NewCFunction(ctx, js_get_app_count, "getAppCount", 0));
  JS_SetPropertyStr(ctx, global, "getApp", JS_NewCFunction(ctx, js_get_app, "getApp", 1));
  JS_SetPropertyStr(ctx, global, "runApp", JS_NewCFunction(ctx, js_run_app, "runApp", 2));
  JS_SetPropertyStr(ctx, global, "storageMode", JS_NewCFunction(ctx, js_storage, "storageMode", 1));
  JS_SetPropertyStr(ctx, global, "appTouch", JS_NewCFunction(ctx, js_app_touch, "appTouch", 3));
  JS_SetPropertyStr(ctx, global, "stopApp", JS_NewCFunction(ctx, js_stop_app, "stopApp", 0));
  JS_SetPropertyStr(ctx, global, "openApps", JS_NewCFunction(ctx, js_open_apps, "openApps", 0));
  JS_SetPropertyStr(ctx, global, "openAppLimit", JS_NewInt32(ctx, APP_WINDOW_LIMIT));
  JS_SetPropertyStr(ctx, global, "closeApp", JS_NewCFunction(ctx, js_close_app, "closeApp", 1));

  JS_SetPropertyStr(ctx, global, "displayWidth", JS_NewInt32(ctx, menu->mode->xres));
  JS_SetPropertyStr(ctx, global, "fontAdvance", JS_NewInt32(ctx, FONT_ADVANCE));
  JS_SetPropertyStr(ctx, global, "fontHeight", JS_NewInt32(ctx, FONT_HEIGHT));
  JS_SetPropertyStr(ctx, global, "displayHeight", JS_NewInt32(ctx, menu->mode->yres));
  JS_SetPropertyStr(ctx, global, "systemStatusHeight", JS_NewInt32(ctx, APP_STATUS_HEIGHT));
  JS_SetPropertyStr(ctx, global, "systemDockHeight", JS_NewInt32(ctx, APP_DOCK_HEIGHT));
  bind_image_viewer(ctx, global);
  if (!register_native_modules(ctx)) {
    JS_FreeValue(ctx, global);
    return JS_EXCEPTION;
  }
  JSValue result  = JS_Eval(ctx, source ? source : script, source ? length : sizeof(script) - 1, "ui.js", JS_EVAL_TYPE_GLOBAL);
  JSValue handler = JS_IsException(result) ? result : JS_GetPropertyStr(ctx, global, "onTouch");
  JS_FreeValue(ctx, result);
  JS_FreeValue(ctx, global);
  return handler;
}

enum touch_phase { TOUCH_DOWN, TOUCH_MOVE, TOUCH_UP, TOUCH_CANCEL, UI_TICK, UI_POWER, UI_RELOAD_FAILED, UI_APP_CLOSED, UI_APP_CHROME, UI_FRAME = 11 };
enum { APP_NAV_BACK = 9, UI_SHOW_RECENTS = 10 };

#define EV_KEY 1
#define KEY_POWER 116
#define KEY_VOLUMEDOWN 114

static int open_button(unsigned code) {
  for (int index = 0; index < 32; index++) {
    char path[32];
    snprintf(path, sizeof(path), "/dev/input/event%d", index);
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    unsigned char keys[96] = {0};
    /* EVIOCGBIT(EV_KEY, sizeof(keys)) */
    if (ioctl(fd, 0x80604521, keys) > code / 8 && (keys[code / 8] & (1u << (code % 8)))) return fd;
    close(fd);
  }
  klog_hex("HELLO_INIT: button not found: ", code);
  return -1;
}

struct ui_presenter {
  int                       fd;
  struct fb_var_screeninfo *mode;
  unsigned char            *base;
  unsigned char            *scratch;
  int                       double_buffered;
  unsigned char            *toast_rows;
  unsigned char            *toast_front;
};

enum { TOAST_HEIGHT = 42 };

static int toast_top(const struct ui *menu) {
  return (int)menu->mode->yres - APP_DOCK_HEIGHT - TOAST_HEIGHT - 12;
}

/* Restaura a região antes do próximo desenho ou captura. */
static void restore_toast(const struct ui *menu, struct ui_presenter *display) {
  if (!display->toast_front) return;
  memcpy(display->toast_front, display->toast_rows, menu->stride * TOAST_HEIGHT);
  display->toast_front = NULL;
}

static void paint_toast(struct ui *menu, struct ui_presenter *display) {
  int top = toast_top(menu);
  if (menu->blanked || !display->toast_rows || top < 0 ||
      !menu->toast[0] || monotonic_us() >= menu->toast_until) return;
  struct ui overlay = {
    .mode = menu->mode,
    .stride = menu->stride,
    .pixels = display->base + menu->stride * display->mode->yoffset,
  };
  display->toast_front = overlay.pixels + top * menu->stride;
  memcpy(display->toast_rows, display->toast_front, menu->stride * TOAST_HEIGHT);
  char label[sizeof(menu->toast)];
  int max_chars = ((int)menu->mode->xres - 40) / FONT_ADVANCE;
  if (max_chars < 0) max_chars = 0;
  snprintf(label, sizeof(label), "%.*s", max_chars, menu->toast);
  int width = strlen(label) * FONT_ADVANCE + 24;
  int left = ((int)menu->mode->xres - width) / 2;
  ui_rect(&overlay, left, top, width, TOAST_HEIGHT, pack_color(menu->mode, 30, 37, 49));
  ui_text(&overlay, top + 14, label, pack_color(menu->mode, 255, 255, 255));
}

struct touch_latency touch_queue, touch_pan;
atomic_uint          touch_coalesced;
atomic_int           touch_monotonic;

static void record_touch_latency(struct touch_latency *metric, uint64_t elapsed) {
  if (elapsed > UINT32_MAX) return;
  if (elapsed > atomic_load(&metric->peak_us)) atomic_store(&metric->peak_us, (unsigned int)elapsed);
  unsigned int bucket = elapsed / TOUCH_BUCKET_US;
  if (bucket >= TOUCH_BUCKET_COUNT) bucket = TOUCH_BUCKET_COUNT - 1;
  atomic_fetch_add_explicit(&metric->buckets[bucket], 1, memory_order_relaxed);
}

static int pan_frame(int fd, struct fb_var_screeninfo *mode) {
  uint64_t start  = monotonic_us();
  int      result = ioctl(fd, FBIOPAN_DISPLAY, mode);
  record_touch_latency(&touch_pan, monotonic_us() - start);
  return result;
}

static void prepare_frame(struct ui *menu, const struct ui_presenter *display) {
  unsigned char *front = display->base + menu->stride * display->mode->yoffset;

  if (display->double_buffered) {
    menu->pixels = display->base + (display->mode->yoffset ? 0 : menu->frame_bytes);
  } else {
    menu->pixels = display->scratch ? display->scratch : front;
  }
  menu->copy_from    = menu->pixels == front ? NULL : front;
  menu->dirty_top    = display->mode->yres;
  menu->dirty_bottom = 0;
}

static void present_frame(struct ui *menu, struct ui_presenter *display) {
  if (menu->dirty_bottom <= menu->dirty_top) {
    return;
  }
  struct fb_var_screeninfo next = *display->mode;

  if (display->double_buffered) {
    next.yoffset = next.yoffset ? 0 : next.yres;
    if (pan_frame(display->fd, &next) == 0) {
      display->mode->yoffset = next.yoffset;
      menu->sync_top         = menu->dirty_top;
      menu->sync_bottom      = menu->dirty_bottom;
      return;
    }
    klog("HELLO_INIT: framebuffer page flip failed; using staged copy\n");
    display->double_buffered = 0;
    menu->sync_top           = 0;
    menu->sync_bottom        = next.yres;
    next                     = *display->mode;
  }
  unsigned char *front = display->base + menu->stride * next.yoffset;
  if (menu->pixels != front) ui_copy_rows(menu, front, menu->pixels, menu->dirty_top, menu->dirty_bottom);
  if (menu->pixels == display->scratch) menu->sync_top = menu->sync_bottom = 0;
  pan_frame(display->fd, &next);
}

enum gesture_target { GESTURE_NONE, GESTURE_APP, DOCK_RECENTS, DOCK_HOME, DOCK_BACK };

struct ui_dispatcher {
  struct ui_presenter *display;
  enum gesture_target  captured;
};

static enum gesture_target touch_target(const struct ui *menu, int x, int y) {
  if (y < APP_STATUS_HEIGHT) return GESTURE_NONE;
  if (y < (int)menu->mode->yres - APP_DOCK_HEIGHT) return GESTURE_APP;
  int width = menu->mode->xres;
  if (x < width / 3) return DOCK_RECENTS;
  if (x < width * 2 / 3) return DOCK_HOME;
  return DOCK_BACK;
}

static enum touch_phase dispatch_app_input(struct ui_dispatcher *self, const struct ui *menu, enum touch_phase phase, int x, int y) {
  enum gesture_target target = touch_target(menu, x, y);
  if (phase != TOUCH_CANCEL) app_state.current->last_activity = monotonic_us();
  if (phase == TOUCH_DOWN) self->captured = target;
  enum gesture_target captured = self->captured;
  if (phase == TOUCH_UP || phase == TOUCH_CANCEL) self->captured = GESTURE_NONE;

  if (captured == GESTURE_APP) {
    if (phase == TOUCH_CANCEL || target != GESTURE_APP) {
      self->captured = GESTURE_NONE;
      app_touch(TOUCH_CANCEL, 0, 0);
    } else {
      app_touch(phase, x, y);
    }
  } else if (phase == TOUCH_UP && captured == target && target >= DOCK_RECENTS) {
    int handled = target == DOCK_BACK && app_touch(APP_NAV_BACK, x, y);
    if (app_state.current->active && !handled) suspend_app();
    if (target == DOCK_RECENTS) return UI_SHOW_RECENTS;
  }
  return UI_APP_CLOSED;
}

static enum touch_phase dispatch_app_event(struct ui_dispatcher *self, const struct ui *menu, enum touch_phase phase, int x, int y) {
  switch (phase) {
    case TOUCH_DOWN:
    case TOUCH_MOVE:
    case TOUCH_UP:
    case TOUCH_CANCEL: return dispatch_app_input(self, menu, phase, x, y);
    case UI_FRAME:
      app_touch(UI_TICK, 0, 0);
      return UI_APP_CLOSED;
    case UI_TICK:
      if (!app_state.current->timeout || monotonic_us() - app_state.current->last_activity < app_state.current->timeout) {
        app_touch(UI_TICK, 0, 0);
        return UI_APP_CLOSED;
      }
      /* O tempo limite de inatividade segue o mesmo caminho do botão Power. */
      /* fall through */
    case UI_POWER:
      app_touch(TOUCH_CANCEL, 0, 0);
      if (app_state.current->active) suspend_app();
      return UI_POWER;
    default: return phase;
  }
}

static void dispatch_frame(struct ui_dispatcher *self, JSContext *ctx, JSValue handler, enum touch_phase phase, int x, int y) {
  struct ui           *menu    = JS_GetContextOpaque(ctx);
  struct ui_presenter *display = self->display;
  prepare_frame(menu, display);

  if (phase == UI_TICK) pump_background_apps();

  if (app_state.current && phase != UI_RELOAD_FAILED) {
    int              previous_color = app_state.current->bar_color;
    enum touch_phase next           = dispatch_app_event(self, menu, phase, x, y);
    if (app_state.current && !app_state.current->active) stop_app();
    if (app_state.current) {
      draw_active_app(menu);
      if (phase == UI_TICK || previous_color != app_state.current->bar_color) {
        JSValue chrome[] = {JS_NewInt32(ctx, UI_APP_CHROME), JS_NewInt32(ctx, app_state.current->bar_color), JS_NewInt32(ctx, 0)};
        JSValue result   = JS_Call(ctx, handler, JS_UNDEFINED, 3, chrome);
        if (JS_IsException(result)) {
          log_js_error(ctx);
        }
        JS_FreeValue(ctx, result);
      }
      if (!menu->copy_from && menu->dirty_top < menu->dirty_bottom) present_frame(menu, display);
      return;
    }
    self->captured = GESTURE_NONE;
    phase          = next;
  }

  if (phase == UI_TICK) {
    uint64_t deadline = monotonic_us() + 100000;
    JS_SetInterruptHandler(JS_GetRuntime(ctx), reload_interrupt, &deadline);
    native_modules_pump(ctx);
    JS_SetInterruptHandler(JS_GetRuntime(ctx), NULL, NULL);
  }

  JSValue args[] = {JS_NewInt32(ctx, phase), JS_NewInt32(ctx, x), JS_NewInt32(ctx, y)};
  JSValue result = JS_Call(ctx, handler, JS_UNDEFINED, 3, args);
  draw_active_app(menu);
  if (JS_IsException(result)) {
    log_js_error(ctx);
  } else if ((JS_ToBool(ctx, result) || phase == UI_TICK) && !menu->copy_from) {
    present_frame(menu, display);
  }

  if (!menu->copy_from && menu->dirty_bottom > menu->dirty_top && (JS_IsException(result) || (phase != UI_TICK && !JS_ToBool(ctx, result)))) {
    menu->sync_top    = 0;
    menu->sync_bottom = display->mode->yres;
  }
  JS_FreeValue(ctx, result);
}

static void dispatch_event(struct ui_dispatcher *self, JSContext *ctx, JSValue handler, enum touch_phase phase, int x, int y) {
  struct ui *menu = JS_GetContextOpaque(ctx);
  restore_toast(menu, self->display);
  dispatch_frame(self, ctx, handler, phase, x, y);
  paint_toast(menu, self->display);
}

static int apply_ui_reload(JSRuntime **runtime, JSContext **ctx, JSValue *handler, struct ui *menu, struct ui_presenter *display) {
  pthread_mutex_lock(&ui_upload_lock);
  char  *script = ui_upload;
  size_t length = ui_upload_size;
  ui_upload     = NULL;
  pthread_mutex_unlock(&ui_upload_lock);
  if (!script) return 0;

  struct ui candidate    = *menu;
  candidate.pixels       = malloc(menu->frame_bytes);
  candidate.copy_from    = NULL;
  candidate.dirty_top    = menu->mode->yres;
  candidate.dirty_bottom = 0;
  JSRuntime *new_runtime = candidate.pixels ? JS_NewRuntime() : NULL;
  JSContext *new_ctx     = new_runtime ? JS_NewContext(new_runtime) : NULL;
  JSValue    new_handler = JS_UNDEFINED;
  if (new_ctx) {
    memcpy(candidate.pixels, display->base + menu->stride * menu->mode->yoffset, menu->frame_bytes);
    uint64_t deadline = monotonic_us() + 500000;
    JS_SetInterruptHandler(new_runtime, reload_interrupt, &deadline);
    new_handler = load_ui(new_ctx, &candidate, script, length);
    JS_SetInterruptHandler(new_runtime, NULL, NULL);
    if (JS_IsException(new_handler)) log_js_error(new_ctx);
  }
  free(script);
  if (!new_ctx || !JS_IsFunction(new_ctx, new_handler)) {
    if (new_ctx) {
      JS_FreeValue(new_ctx, new_handler);
      native_modules_close(new_ctx);
      JS_FreeContext(new_ctx);
    }
    if (new_runtime) JS_FreeRuntime(new_runtime);
    free(candidate.pixels);
    return 0;
  }

  suspend_app();
  prepare_frame(menu, display);
  memcpy(menu->pixels, candidate.pixels, menu->frame_bytes);
  free(candidate.pixels);
  menu->copy_from    = NULL;
  menu->dirty_top    = 0;
  menu->dirty_bottom = menu->mode->yres;
  present_frame(menu, display);

  JS_FreeValue(*ctx, *handler);
  native_modules_close(*ctx);
  JS_FreeContext(*ctx);
  JS_FreeRuntime(*runtime);
  JS_SetContextOpaque(new_ctx, menu);
  *ctx     = new_ctx;
  *runtime = new_runtime;
  *handler = new_handler;
  return 1;
}

enum ui_event_source { UI_INPUT_TOUCH, UI_INPUT_POWER, UI_INPUT_VOLUME, UI_INPUT_TIMER, UI_INPUT_COUNT };
enum { UI_TICK_MS = 250, DOOM_FRAME_MS = 29 };

/* A soltura fica pendente até o próximo SYN_REPORT do evdev. */
enum touch_contact_state { CONTACT_IDLE, CONTACT_STARTED, CONTACT_RELEASED };

static int set_ui_timer(int fd, int ms) {
  const struct itimerspec interval = {
    .it_value    = {.tv_nsec = ms * 1000000L},
    .it_interval = {.tv_nsec = ms * 1000000L},
  };
  return timerfd_settime(fd, 0, &interval, NULL);
}

static void close_event_source(struct pollfd *source) {
  if (source->fd >= 0) close(source->fd);
  source->fd = -1;
}

static enum touch_phase timer_phase(uint64_t *next_maintenance) {  uint64_t now = monotonic_us();
  if (now < *next_maintenance) return UI_FRAME;
  *next_maintenance = now + UI_TICK_MS * 1000;
  return UI_TICK;
}

static int read_button(int fd, unsigned code, int *held) {
  struct touch_event key;
  ssize_t            count;
  do {
    count = read(fd, &key, sizeof(key));
  } while (count < 0 && errno == EINTR);
  if (count != sizeof(key)) return 0;
  if (key.type == EV_KEY && key.code == code && key.value <= 1) *held = key.value;
  return 1;
}

static void dispatch_pending_move(struct ui_dispatcher *dispatcher, JSContext *ctx, JSValue handler, int *pending, int x, int y) {
  if (!*pending) return;
  *pending = 0;
  dispatch_event(dispatcher, ctx, handler, TOUCH_MOVE, x, y);
}

void ui_run(int fb, struct fb_var_screeninfo *vi, unsigned char *base, u32 stride, u32 bytes) {
  // Registra a inicialização da interface de usuário
  if (vi->bits_per_pixel != 32 || stride < vi->xres * 4 || vi->xoffset != 0 || (stride & 3) || (unsigned long long)stride * (vi->yoffset + vi->yres) > bytes) {
    klog("HELLO_INIT: unsupported touch framebuffer layout\r\n");
    return;
  }

  // Configura a estrutura da interface de usuário (UI) com as informações do framebuffer
  struct ui menu = {
    .stride      = stride,
    .mode        = vi,
    .frame_bytes = (size_t)stride * vi->yres,
    .sync_bottom = vi->yres,
  };

  // Configura a estrutura do apresentador de UI com as informações do framebuffer e buffers duplos, se aplicável
  struct ui_presenter display = {
    .fd              = fb,
    .mode            = vi,
    .base            = base,
    .double_buffered = (vi->yoffset == 0 || vi->yoffset == vi->yres) && vi->yres <= vi->yres_virtual / 2 && menu.frame_bytes <= bytes / 2,
  };

  void *scratch = mmap(NULL, menu.frame_bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (scratch != MAP_FAILED) {
    display.scratch = scratch;
  }
  display.toast_rows = malloc(stride * TOAST_HEIGHT);

  prepare_frame(&menu, &display);

  // Js responsável pelo S.O principal
  JSRuntime *runtime = JS_NewRuntime();
  JSContext *ctx     = runtime ? JS_NewContext(runtime) : NULL;
  JSValue    handler = ctx ? load_ui(ctx, &menu, NULL, 0) : JS_UNDEFINED;

  if (!ctx || !JS_IsFunction(ctx, handler)) {
    if (ctx && JS_IsException(handler)) {
      log_js_error(ctx);
    } else {
      klog("HELLO_INIT: QuickJS UI initialization failed\n");
    }
    ui_text(&menu, 200, "QUICKJS UI ERROR", pack_color(vi, 255, 255, 255));
    present_frame(&menu, &display);
    goto cleanup;
  }
  /* O primeiro quadro aparece antes de abrir o dispositivo de toque. */
  present_frame(&menu, &display);

  struct axis_info x_axis, y_axis;
  int              touch = -1;

  /* O driver pode registrar o dispositivo evdev depois do framebuffer.
     As tentativas aguardam o dispositivo, não um toque do usuário:
     são até 40 pausas de 50 ms, além do tempo de cada busca. */
  for (int attempt = 0; attempt < 40 && touch < 0; attempt++) {
    touch = open_touch(&x_axis, &y_axis);
    if (touch < 0) {
      sleep_ms50();
    }
  }

  if (touch < 0) {
    /* Sem o dispositivo, a UI encerra antes de entrar no loop de eventos. */
    klog("HELLO_INIT: multitouch device not found\r\n");
    goto cleanup;
  }

  enum touch_contact_state contact = CONTACT_IDLE;
  int                      slot = 0, down = 0, have_x = 0, have_y = 0, changed = 0;
  s32                      raw_x = 0, raw_y = 0;
  struct touch_event       event;
  int                      clock_id = CLOCK_MONOTONIC;

  /* Solicita timestamps monotônicos ao evdev (EVIOCSCLOCKID no ARM32). */
  int timed = ioctl(touch, 0x400445a0, &clock_id) == 0;
  atomic_store(&touch_monotonic, timed);
  int          pending = 0, pending_x = 0, pending_y = 0;
  unsigned int drained = 0;
  /* A partir daqui, o loop aguarda eventos de toque, Power e timer. */
  klog("HELLO_INIT: waiting for touch\r\n");

  unsigned int  logged_events         = 0;
  struct pollfd input[UI_INPUT_COUNT] = {
    [UI_INPUT_TOUCH] = {.fd = touch, .events = POLLIN},
    [UI_INPUT_POWER] = {.fd = open_button(KEY_POWER), .events = POLLIN},
    [UI_INPUT_VOLUME] = {.fd = open_button(KEY_VOLUMEDOWN), .events = POLLIN},
    [UI_INPUT_TIMER] = {.fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK), .events = POLLIN},
  };
  struct ui_dispatcher dispatcher    = {.display = &display};
  int timer_ms = 0;
  unsigned touch_batch = 0;
  uint64_t next_tick = 0, next_maintenance = 0;
  uint64_t power_deadline = 0;
  int power_held = 0, volume_held = 0;

  for (;;) {
    if (atomic_load(&ui_reload_requested)) {
      restore_toast(&menu, &display);
      int applied = apply_ui_reload(&runtime, &ctx, &handler, &menu, &display);
      if (!applied) {
        dispatch_event(&dispatcher, ctx, handler, UI_RELOAD_FAILED, 0, 0);
      } else {
        dispatcher.captured = GESTURE_NONE;
        contact             = CONTACT_IDLE;
        down = changed = pending = 0;
      }
      pthread_mutex_lock(&ui_reload_lock);
      atomic_store(&ui_reload_requested, 0);
      ui_reload_result = applied;
      pthread_cond_broadcast(&ui_reload_done);
      pthread_mutex_unlock(&ui_reload_lock);
    }
    /* O evdev e o timer acordam o loop. Se o timer falhar, o prazo monotônico mantém os ticks usando o tempo limite do poll. */
    int wait_ms = pending ? 0 : -1;
    /* Só o Doom em primeiro plano recebe quadros extras. O tick de
       manutenção continua cuidando dos apps em segundo plano. */
    /* Apps interativos pedem quadros mais frequentes. O terminal desenha
       uma grade inteira, então usa um ritmo menor que o jogo. */
    int interval_hint = 0;
    if (app_state.current) {
      if (!strcmp(app_state.current->id, "doom")) interval_hint = DOOM_FRAME_MS;
      else if (!strcmp(app_state.current->id, "terminal")) interval_hint = 100;
    }
    int interval_ms = interval_hint ? interval_hint : UI_TICK_MS;
    int fast = interval_hint != 0;
    if (interval_ms != timer_ms) {
      timer_ms = interval_ms;
      next_tick = monotonic_us() + timer_ms * 1000;
      if (input[UI_INPUT_TIMER].fd >= 0 && set_ui_timer(input[UI_INPUT_TIMER].fd, timer_ms) < 0)
        close_event_source(&input[UI_INPUT_TIMER]);
    }
    if (input[UI_INPUT_TIMER].fd < 0) {
      uint64_t now = monotonic_us();
      if (now >= next_tick) {
        next_tick = now + timer_ms * 1000;
        dispatch_event(&dispatcher, ctx, handler, fast ? timer_phase(&next_maintenance) : UI_TICK, 0, 0);
        now = monotonic_us();
      }
      wait_ms = pending || now >= next_tick ? 0 : (int)((next_tick - now + 999) / 1000);
    }
    if (power_deadline) {
      uint64_t now = monotonic_us();
      int power_wait = now >= power_deadline ? 0 : (int)((power_deadline - now + 999) / 1000);
      if (wait_ms < 0 || power_wait < wait_ms) wait_ms = power_wait;
    }
    int available = poll(input, UI_INPUT_COUNT, wait_ms);
    if (available < 0 && errno == EINTR) continue;
    if (available < 0) break;
    /* Dá uma janela curta para o segundo botão antes de bloquear a tela. */
    if (input[UI_INPUT_VOLUME].revents & POLLIN)
      read_button(input[UI_INPUT_VOLUME].fd, KEY_VOLUMEDOWN, &volume_held);
    if (input[UI_INPUT_POWER].revents & POLLIN) {
      int was_held = power_held;
      read_button(input[UI_INPUT_POWER].fd, KEY_POWER, &power_held);
      if (power_held && !was_held) power_deadline = monotonic_us() + 220000;
    }
    if (power_deadline && power_held && volume_held && !menu.blanked) {
      power_deadline = 0;
      restore_toast(&menu, &display);
      int saved = save_screenshot(&menu, display.base + stride * vi->yoffset);
      show_toast(&menu, saved ? "Captura salva" : "Falha ao salvar captura");
      paint_toast(&menu, &display);
    } else if (power_deadline && (!power_held || monotonic_us() >= power_deadline)) {
      power_deadline = 0;
      contact = CONTACT_IDLE;
      down = changed = pending = 0;
      dispatch_event(&dispatcher, ctx, handler, UI_POWER, 0, 0);
    }
    if (input[UI_INPUT_POWER].revents & (POLLERR | POLLHUP | POLLNVAL)) {
      close_event_source(&input[UI_INPUT_POWER]);
    }
    if (input[UI_INPUT_VOLUME].revents & (POLLERR | POLLHUP | POLLNVAL)) {
      close_event_source(&input[UI_INPUT_VOLUME]);
      volume_held = 0;
    }
    int touch_ready = !!(input[UI_INPUT_TOUCH].revents & POLLIN);
    if (!touch_ready) touch_batch = 0;
    /* Um toque chega em vários registros evdev. Drene a fila antes de
       desenhar outro quadro, com um limite para não parar a animação. */
    if ((input[UI_INPUT_TIMER].revents & POLLIN) &&
        (!fast || !touch_ready || touch_batch >= 64)) {
      uint64_t expirations;
      touch_batch = 0;
      dispatch_pending_move(&dispatcher, ctx, handler, &pending, pending_x, pending_y);
      /* Após um atraso, basta um tick; não repita os ticks acumulados. */
      ssize_t count = read(input[UI_INPUT_TIMER].fd, &expirations, sizeof(expirations));
      if (count == sizeof(expirations))
        dispatch_event(&dispatcher, ctx, handler, fast ? timer_phase(&next_maintenance) : UI_TICK, 0, 0);
      else if (count >= 0 || (errno != EINTR && errno != EAGAIN))
        close_event_source(&input[UI_INPUT_TIMER]);
    }
    if (input[UI_INPUT_TIMER].revents & (POLLERR | POLLHUP | POLLNVAL)) close_event_source(&input[UI_INPUT_TIMER]);
    if (!touch_ready) {
      if (input[UI_INPUT_TOUCH].revents) break;
      dispatch_pending_move(&dispatcher, ctx, handler, &pending, pending_x, pending_y);
      continue;
    }
    long count = read(touch, &event, sizeof(event));
    if (count < 0 && errno == EINTR) continue; /* EINTR */
    if (count != sizeof(event)) {
      klog_hex("HELLO_INIT: touch read result = ", count);
      break;
    }
    if (touch_batch < 64) touch_batch++;
    if (logged_events < 24) {
      klog_hex("HELLO_INIT: touch type/code = ", ((u32)event.type << 16) | event.code);
      klog_hex("HELLO_INIT: touch value = ", event.value);
      logged_events++;
    }
    /* O evdev envia os eixos separadamente. Use a posição completa no
       SYN_REPORT e acompanhe apenas o contato principal (slot zero). */
    if (event.type == EV_ABS && event.code == ABS_MT_SLOT) {
      slot = event.value;
    } else if (event.type == EV_ABS && slot == 0) {
      switch (event.code) {
        case ABS_MT_TRACKING_ID:
          down    = event.value >= 0;
          contact = !down && contact == CONTACT_STARTED ? CONTACT_RELEASED : CONTACT_IDLE;
          changed = down;
          break;
        case ABS_MT_POSITION_X:
          raw_x  = event.value;
          have_x = changed = 1;
          break;
        case ABS_MT_POSITION_Y:
          raw_y  = event.value;
          have_y = changed = 1;
          break;
      }
    } else if (event.type == EV_SYN && event.code == SYN_DROPPED) {
      down = have_x = have_y = changed = 0;
      contact                          = CONTACT_IDLE;
      pending                          = 0;
      dispatch_event(&dispatcher, ctx, handler, TOUCH_CANCEL, 0, 0);
    } else if (event.type == EV_SYN && event.code == SYN_REPORT && contact == CONTACT_RELEASED) {
      dispatch_pending_move(&dispatcher, ctx, handler, &pending, pending_x, pending_y);
      int x = screen_coordinate(raw_x, &x_axis, vi->xres);
      int y = screen_coordinate(raw_y, &y_axis, vi->yres);
      dispatch_event(&dispatcher, ctx, handler, TOUCH_UP, x, y);
      contact = CONTACT_IDLE;
    } else if (event.type == EV_SYN && event.code == SYN_REPORT && down && have_x && have_y && changed) {
      int x = screen_coordinate(raw_x, &x_axis, vi->xres);
      int y = screen_coordinate(raw_y, &y_axis, vi->yres);
      if (timed) {
        uint64_t stamp = (uint64_t)event.seconds * 1000000 + event.microseconds;
        uint64_t now   = monotonic_us();
        if (now >= stamp) record_touch_latency(&touch_queue, now - stamp);
      }
      if (contact == CONTACT_STARTED) {
        if (pending) {
          atomic_fetch_add(&touch_coalesced, 1);
        } else {
          drained   = 0;
          pending   = 1;
          pending_x = x;
          pending_y = y;
        }
      } else {
        dispatch_event(&dispatcher, ctx, handler, TOUCH_DOWN, x, y);
      }
      contact = CONTACT_STARTED;
      changed = 0;
    }
    /* Limita o lote para que uma fila cheia não atrase o movimento indefinidamente. */
    if (pending && ++drained >= 64) {
      dispatch_pending_move(&dispatcher, ctx, handler, &pending, pending_x, pending_y);
    }
  }
  klog("HELLO_INIT: touch read stopped\r\n");
  for (int i = 0; i < UI_INPUT_COUNT; i++) close_event_source(&input[i]);
cleanup:
  restore_toast(&menu, &display);
  free(display.toast_rows);
  close_all_apps();
  if (display.scratch) {
    munmap(display.scratch, menu.frame_bytes);
  }

  if (ctx) {
    JS_FreeValue(ctx, handler);
    native_modules_close(ctx);
    JS_FreeContext(ctx);
  }

  if (runtime) {
    JS_FreeRuntime(runtime);
  }
}

/* ------------------------------------------------------------------ */
/* Inicialização do ambiente e do framebuffer                         */
/* ------------------------------------------------------------------ */
