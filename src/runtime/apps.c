#include "apps.h"
#include "graphics/images.h"
#include "network/http.h"
#include "runtime/native-modules.h"
#include "system/settings.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "quickjs.h"
#include <dirent.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define APPS_DIR "/home/apps"
#define BUNDLED_APPS_DIR "/apps"
#define APP_TAR_MAGIC "ustar"
#define LIMIT_PARSE_MEMORY 2 * 1024 * 1024 // 2 MB de memória por aplicativo
#define LIMIT_APP_MEMORY 8 * 1024 * 1024   // 8 MB de memória por aplicativo

struct app_state app_state = {.catalog_lock = PTHREAD_MUTEX_INITIALIZER};

typedef struct {
  char       id[64];
  struct ui  window;
  JSRuntime *runtime;
  JSContext *ctx;
  JSValue    module_namespace, module_startup;
  int        active, bar_color;
  pid_t      helper_pid;
  int        helper_socket;
  void      *helper_frame;
  size_t     helper_size;
  int        helper_pending;
} app_runtime;

enum { WORKER_CONTROL = 100, WORKER_FRAME = 101, APP_BACKGROUND_TICK = -1 };

struct app_launch {
  app_manifest             manifest;
  struct fb_var_screeninfo mode;
  int                      stride;
  size_t                   frame_bytes;
};

struct app_event {
  int phase, x, y;
};
struct app_reply {
  int active, handled, bar_color, dirty_top, dirty_bottom;
};

static void free_app(app_runtime *app) {
  if (app->helper_pid > 0) {
    close(app->helper_socket);
    kill(app->helper_pid, SIGKILL);
    while (waitpid(app->helper_pid, NULL, 0) < 0 && errno == EINTR) {}
    munmap(app->helper_frame, app->helper_size);
  }
  native_modules_close(app->ctx);
  JS_FreeValue(app->ctx, app->module_startup);
  JS_FreeValue(app->ctx, app->module_namespace);
  JS_FreeContext(app->ctx);
  JS_FreeRuntime(app->runtime);
  free(app);
}

// TAR header (POSIX ustar format)
typedef struct {
  char name[100];
  char mode[8];
  char uid[8];
  char gid[8];
  char size[12];
  char mtime[12];
  char checksum[8];
  char typeflag;
  char linkname[100];
  char magic[6];
  char version[2];
  char uname[32];
  char gname[32];
  char devmajor[8];
  char devminor[8];
  char prefix[155];
  char padding[12];
} tar_header;

// Forward declarations
static app_runtime *create_app_runtime(const app_manifest *manifest, struct ui *menu);

// Parse TAR size field (octal string)
static unsigned int tar_parse_size(const char *size_str) {
  unsigned int size = 0;
  for (int i = 0; i < 11 && size_str[i] >= '0' && size_str[i] <= '7'; i++) {
    size = size * 8 + (size_str[i] - '0');
    if (size > APP_PACKAGE_LIMIT) {
      return 0;
    }
  }
  return size;
}

static int manifest_field(JSContext *ctx, JSValueConst json, const char *key, char *out, size_t capacity) {
  JSValue     value  = JS_GetPropertyStr(ctx, json, key);
  size_t      length = 0;
  const char *text   = JS_IsString(value) ? JS_ToCStringLen(ctx, &length, value) : NULL;
  int         valid  = text && length && length < capacity && strlen(text) == length;

  if (valid) {
    memcpy(out, text, length + 1);
  }

  if (text) {
    JS_FreeCString(ctx, text);
  }

  JS_FreeValue(ctx, value);
  return valid;
}

/* Optional root-level icon asset; directories and traversal are deliberately rejected. */
static void manifest_icon(JSContext *ctx, JSValueConst json, char *out, size_t capacity) {
  JSValue     value  = JS_GetPropertyStr(ctx, json, "icon");
  size_t      length = 0;
  const char *text   = JS_IsString(value) ? JS_ToCStringLen(ctx, &length, value) : NULL;
  int         valid  = text && length > 4 && length < capacity && !strchr(text, '/') && !strchr(text, '\\') && !strstr(text, "..") && !strcmp(text + length - 4, ".png");
  for (size_t i = 0; valid && i < length; i++) {
    char c = text[i];
    valid = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
  }
  if (valid) memcpy(out, text, length + 1);
  if (text) JS_FreeCString(ctx, text);
  JS_FreeValue(ctx, value);
}

static void manifest_tile_color(JSContext *ctx, JSValueConst json, app_manifest *manifest) {
  JSValue     value  = JS_GetPropertyStr(ctx, json, "tileColor");
  size_t      length = 0;
  const char *text   = JS_IsString(value) ? JS_ToCStringLen(ctx, &length, value) : NULL;
  int         valid  = text && length == 6;
  uint32_t    color  = 0;
  for (size_t i = 0; valid && i < length; i++) {
    char c = text[i];
    unsigned digit;
    if (c >= '0' && c <= '9') digit = (unsigned)(c - '0');
    else if (c >= 'a' && c <= 'f') digit = (unsigned)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') digit = (unsigned)(c - 'A' + 10);
    else { valid = 0; break; }
    color = (color << 4) | digit;
  }
  if (valid) {
    manifest->tile_color = color;
    manifest->tile_color_set = 1;
  }
  if (text) JS_FreeCString(ctx, text);
  JS_FreeValue(ctx, value);
}

// Passa o conteúdo do manifest.json para o parser e preenche a estrutura app_manifest
static int parse_manifest(const char *text, size_t size, app_manifest *manifest) {
  JSRuntime *runtime = JS_NewRuntime();
  if (!runtime) {
    return 0;
  }

  JS_SetMemoryLimit(runtime, LIMIT_PARSE_MEMORY);
  JSContext *ctx   = JS_NewContext(runtime);
  int        valid = 0;

  if (ctx) {
    JSValue json = JS_ParseJSON(ctx, text, size, "manifest.json");
    valid        = JS_IsObject(json) && manifest_field(ctx, json, "id", manifest->id, sizeof(manifest->id)) && manifest_field(ctx, json, "name", manifest->name, sizeof(manifest->name)) &&
                   manifest_field(ctx, json, "entry", manifest->entry, sizeof(manifest->entry));
    if (valid) {
      JSValue type = JS_GetPropertyStr(ctx, json, "type");
      if (!JS_IsUndefined(type)) {
        char name[8];
        valid = manifest_field(ctx, json, "type", name, sizeof(name)) && (!strcmp(name, "script") || !strcmp(name, "module"));
        if (valid) manifest->module = !strcmp(name, "module");
      }
      JS_FreeValue(ctx, type);
      if (valid) {
        manifest_icon(ctx, json, manifest->icon, sizeof(manifest->icon));
        manifest_tile_color(ctx, json, manifest);
      }
    }
    JS_FreeValue(ctx, json);
    JS_FreeContext(ctx);
  }
  JS_FreeRuntime(runtime);
  return valid;
}

static FILE *open_package(const char *path) {
  int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return NULL;
  struct stat info;
  FILE       *file = NULL;
  if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_size <= APP_PACKAGE_LIMIT) file = fdopen(fd, "rb");
  if (!file) close(fd);
  return file;
}

// Read TAR and extract manifest.json
static int read_tar_manifest(const char *tar_path, app_manifest *manifest) {
  FILE *f = open_package(tar_path);
  if (!f) return 0;

  tar_header header;
  int        found = 0;

  while (!found && fread(&header, sizeof(header), 1, f) == 1) {
    // Check for valid TAR header
    if (header.magic[0] == '\0' || memcmp(header.magic, APP_TAR_MAGIC, 5) != 0) {
      break;
    }

    // Look for manifest.json
    if (strncmp(header.name, "manifest.json", 13) == 0 && header.typeflag == '0') {
      unsigned int size = tar_parse_size(header.size);
      if (size > 0 && size <= 4096) {
        char json[4097];
        if (fread(json, 1, size, f) == size) {
          json[size] = 0;
          found      = parse_manifest(json, size, manifest);
        }
      }
      break;
    }

    // Skip to next file
    unsigned int size   = tar_parse_size(header.size);
    unsigned int blocks = (size + 511) / 512;
    fseek(f, blocks * 512, SEEK_CUR);
  }

  fclose(f);
  size_t id_length = strspn(manifest->id, "abcdefghijklmnopqrstuvwxyz0123456789-_");
  return found && id_length && !manifest->id[id_length] && manifest->name[0] && manifest->entry[0] && strlen(manifest->entry) < sizeof(header.name) && !strchr(manifest->entry, '/') && !strchr(manifest->entry, '\\');
}

static void load_manifest_icon(const char *package_path, app_manifest *manifest) {
  if (!manifest->icon[0]) return;
  FILE *file = open_package(package_path);
  if (!file) return;

  tar_header header;
  while (fread(&header, sizeof(header), 1, file) == 1) {
    if (header.magic[0] == '\0' || memcmp(header.magic, APP_TAR_MAGIC, 5) != 0) break;
    unsigned int size = tar_parse_size(header.size);
    size_t name_length = strnlen(header.name, sizeof(header.name));
    if (header.typeflag == '0' && name_length == strlen(manifest->icon) &&
        !memcmp(header.name, manifest->icon, name_length)) {
      if (size > 0 && size <= 128 * 1024) {
        unsigned char *encoded = malloc(size);
        if (encoded) {
          if (fread(encoded, 1, size, file) == size)
            manifest->icon_loaded = decode_app_icon_png(encoded, size, manifest->icon_rgba, sizeof(manifest->icon_rgba));
          free(encoded);
        }
      }
      break;
    }
    if (!size) break;
    unsigned int blocks = (size + 511) / 512;
    if (fseek(file, (long)blocks * 512, SEEK_CUR)) break;
  }
  fclose(file);
}

// Pesquisa o diretório de aplicativos e carrega os manifests
static void app_package_path(char *path, size_t size, const char *id) {
  snprintf(path, size, "%s/%s.hlapp", APPS_DIR, id);
  if (access(path, F_OK) != 0) {
    snprintf(path, size, "%s/%s.hlapp", BUNDLED_APPS_DIR, id);
  }
}

static void scan_app_dir(const char *directory) {
  DIR *dir = opendir(directory);
  if (!dir) return;

  struct dirent *entry;
  while ((entry = readdir(dir))) {
    if (entry->d_name[0] == '.') {
      continue;
    }

    // Check if it's a .hlapp file
    char *ext = strrchr(entry->d_name, '.');
    if (!ext || strcmp(ext, ".hlapp") != 0) {
      continue;
    }

    char path[256];
    snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);

    // Read manifest
    app_manifest manifest = {0};
    if (app_state.catalog_count < 64 && read_tar_manifest(path, &manifest) && strlen(manifest.id) == (size_t)(ext - entry->d_name) && !strncmp(manifest.id, entry->d_name, ext - entry->d_name)) {
      char preferred[256];
      app_package_path(preferred, sizeof(preferred), manifest.id);
      if (strcmp(path, preferred) != 0) continue;
      load_manifest_icon(path, &manifest);
      // Add to apps list
      app_manifest *updated = realloc(app_state.catalog, (app_state.catalog_count + 1) * sizeof(app_manifest));
      if (updated) {
        app_state.catalog = updated;
        manifest.loaded = 1;
        app_state.catalog[app_state.catalog_count++] = manifest;
      }
    }
  }

  closedir(dir);
}

static void scan_apps(void) {
  mkdir(APPS_DIR, 0755);
  scan_app_dir(APPS_DIR);
  scan_app_dir(BUNDLED_APPS_DIR);
}

// Pega a contagem de aplicativos disponíveis
int get_app_count(void) {
  return app_state.catalog_count;
}

// Pega o manifesto de um aplicativo pelo índice
app_manifest *get_app(int index) {
  if (index < 0 || index >= app_state.catalog_count) return NULL;
  return &app_state.catalog[index];
}

// ============================================================================
// App Runtime - Isolated QuickJS runtime per app
// ============================================================================

// Constantes relacionadas à interface do aplicativo

// Cria o retângulo para respeitar a área visível do aplicativo, considerando a barra de status e o dock
static JSValue app_rect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  // Verifica se o número de argumentos está correto
  if (argc != 5) {
    return JS_ThrowTypeError(ctx, "rect requires five arguments");
  }
  int32_t y, height;

  // Converte os argumentos y e height para inteiros
  if (JS_ToInt32(ctx, &y, argv[1]) || JS_ToInt32(ctx, &height, argv[3])) {
    return JS_EXCEPTION;
  }

  struct ui *menu   = JS_GetContextOpaque(ctx);
  int        bottom = (int)menu->mode->yres - APP_DOCK_HEIGHT;

  if (y < 0 || y >= bottom || height <= 0) {
    return JS_UNDEFINED;
  }

  if (y < APP_STATUS_HEIGHT) {
    height -= APP_STATUS_HEIGHT - y;
    y = APP_STATUS_HEIGHT;

    if (height <= 0) {
      return JS_UNDEFINED;
    }
  }

  if (height > bottom - y) {
    height = bottom - y;
  }

  // Chama a função js_rect com os argumentos ajustados
  JSValue args[] = {argv[0], JS_NewInt32(ctx, y), argv[2], JS_NewInt32(ctx, height), argv[4]};
  return js_rect(ctx, this_val, 5, args);
}

// Função para desenhar texto na área visível do aplicativo, respeitando a barra de status e o dock
static JSValue app_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  // Verifica se o número de argumentos está correto
  if (argc != 4) {
    return JS_ThrowTypeError(ctx, "text requires four arguments");
  }

  int32_t  x, y;
  uint32_t rgb;
  // Converte os argumentos x, y e rgb para inteiros
  if (JS_ToInt32(ctx, &x, argv[0]) || JS_ToInt32(ctx, &y, argv[1]) || JS_ToUint32(ctx, &rgb, argv[3])) {
    return JS_EXCEPTION;
  }

  // Verifica se as coordenadas estão dentro da área visível do aplicativo
  struct ui *menu = JS_GetContextOpaque(ctx);
  if (x < 0 || x >= (int)menu->mode->xres || y < APP_STATUS_HEIGHT || y > (int)menu->mode->yres - APP_DOCK_HEIGHT - FONT_HEIGHT) {
    return JS_UNDEFINED;
  }

  // Converte o argumento label para uma string C
  const char *label = JS_ToCString(ctx, argv[2]);
  // Verifica se a conversão para string foi bem-sucedida
  if (!label) return JS_EXCEPTION;

  // Verifica se o comprimento do label é válido
  if (strlen(label) <= 128) {
    ui_text_at(menu, x, y, label, pack_color(menu->mode, rgb >> 16, rgb >> 8 & 255, rgb & 255));
  }

  // Libera a memória alocada para a string label
  JS_FreeCString(ctx, label);
  return JS_UNDEFINED;
}

// Função para sinalizar a saída do aplicativo ativo
static JSValue app_exit(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  // Marca o aplicativo ativo como inativo, sinalizando sua saída
  app_runtime *app = JS_GetRuntimeOpaque(JS_GetRuntime(ctx));
  app->active      = 0;
  return JS_UNDEFINED;
}

// Função para definir a cor da barra do aplicativo ativo
static JSValue app_set_bar_color(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  double color = -1;

  // Verifica se foi passado um argumento e se ele não é nulo
  if (!argc || JS_IsNull(argv[0])) {
    return JS_FALSE; // Retorna falso se o argumento for nulo
  }

  // Verifica se o argumento é um número válido dentro do intervalo de cores
  if (!JS_IsNumber(argv[0]) || JS_ToFloat64(ctx, &color, argv[0]) || !(color >= 0 && color <= 0xffffff) || color != (int)color) {
    return JS_FALSE;
  }

  app_runtime *app = JS_GetRuntimeOpaque(JS_GetRuntime(ctx));
  app->bar_color   = (int)color;
  return JS_TRUE;
}

// Função para criar um runtime isolado para um aplicativo, configurando seu contexto e API
static app_runtime *create_app_runtime(const app_manifest *manifest, struct ui *menu) {
  app_runtime *app = calloc(1, sizeof(app_runtime));
  if (!app) return NULL;
  app->module_namespace = app->module_startup = JS_UNDEFINED;

  strncpy(app->id, manifest->id, sizeof(app->id) - 1);

  // Inicializa o runtime do aplicativo
  app->runtime = JS_NewRuntime();
  if (!app->runtime) {
    free(app);
    return NULL;
  }

  // Define o limite de memória para o runtime do aplicativo
  JS_SetMemoryLimit(app->runtime, LIMIT_APP_MEMORY);
  app->ctx = JS_NewContext(app->runtime);
  if (!app->ctx) {
    JS_FreeRuntime(app->runtime);
    free(app);
    return NULL;
  }

  // Setup app API functions and global properties
  JS_SetRuntimeOpaque(app->runtime, app);
  JS_SetContextOpaque(app->ctx, &app->window);
  if (!register_native_modules(app->ctx)) {
    log_js_error(app->ctx);
    JS_FreeContext(app->ctx);
    JS_FreeRuntime(app->runtime);
    free(app);
    return NULL;
  }
  JSValue global = JS_GetGlobalObject(app->ctx);
  JS_SetPropertyStr(app->ctx, global, "rect", JS_NewCFunction(app->ctx, app_rect, "rect", 5));
  JS_SetPropertyStr(app->ctx, global, "text", JS_NewCFunction(app->ctx, app_text, "text", 4));
  JS_SetPropertyStr(app->ctx, global, "exit", JS_NewCFunction(app->ctx, app_exit, "exit", 0));
  JS_SetPropertyStr(app->ctx, global, "setBarColor", JS_NewCFunction(app->ctx, app_set_bar_color, "setBarColor", 1));
  JS_SetPropertyStr(app->ctx, global, "appWidth", JS_NewInt32(app->ctx, menu->mode->xres));
  JS_SetPropertyStr(app->ctx, global, "appHeight", JS_NewInt32(app->ctx, menu->mode->yres - APP_DOCK_HEIGHT));
  JS_SetPropertyStr(app->ctx, global, "appTop", JS_NewInt32(app->ctx, APP_STATUS_HEIGHT));
  JS_SetPropertyStr(app->ctx, global, "fontAdvance", JS_NewInt32(app->ctx, FONT_ADVANCE));
  JS_SetPropertyStr(app->ctx, global, "fontHeight", JS_NewInt32(app->ctx, FONT_HEIGHT));

  if (!strcmp(manifest->id, "mini-http")) {
    JS_SetPropertyStr(app->ctx, global, "httpRequest", JS_NewCFunction(app->ctx, js_http_request, "httpRequest", 4));
    JS_SetPropertyStr(app->ctx, global, "httpResult", JS_NewCFunction(app->ctx, js_http_result, "httpResult", 0));
  }
  if (!strcmp(manifest->id, "notes")) JS_SetPropertyStr(app->ctx, global, "noteStorage", JS_NewCFunction(app->ctx, js_note_storage, "noteStorage", 1));
  if (!strcmp(manifest->id, "gallery")) {
    bind_image_viewer(app->ctx, global);
    JS_SetPropertyStr(app->ctx, global, "galleryList", JS_NewCFunction(app->ctx, js_gallery_list, "galleryList", 1));
  }
  JS_FreeValue(app->ctx, global);

  app->active    = 1;
  app->bar_color = -1;
  return app;
}

static char *read_app_script(const char *tar_path, const char *entry, unsigned int *size) {
  FILE *f = open_package(tar_path);
  if (!f) return NULL;

  tar_header   header;
  char        *main_js   = NULL;
  unsigned int main_size = 0;

  while (fread(&header, sizeof(header), 1, f) == 1) {
    if (header.magic[0] == '\0' || memcmp(header.magic, APP_TAR_MAGIC, 5) != 0) break;

    if (strncmp(header.name, entry, sizeof(header.name)) == 0 && header.typeflag == '0') {
      main_size = tar_parse_size(header.size);
      if (!main_size) break;
      main_js = malloc(main_size + 1);
      if (main_js) {
        if (fread(main_js, 1, main_size, f) != main_size) {
          free(main_js);
          main_js = NULL;
        } else {
          main_js[main_size] = '\0';
        }
      }
      break;
    }

    unsigned int size   = tar_parse_size(header.size);
    unsigned int blocks = (size + 511) / 512;
    fseek(f, blocks * 512, SEEK_CUR);
  }

  fclose(f);
  *size = main_size;
  return main_js;
}

static JSValue evaluate_app_module(app_runtime *app, const char *name, const char *source, size_t size) {
  JSValue compiled = JS_Eval(app->ctx, source, size, name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
  if (JS_IsException(compiled)) return compiled;
  JSModuleDef *module = JS_VALUE_GET_PTR(compiled);
  JSValue      result = JS_EvalFunction(app->ctx, compiled);
  if (JS_IsException(result)) return result;
  app->module_namespace = JS_GetModuleNamespace(app->ctx, module);
  if (JS_IsException(app->module_namespace)) {
    JS_FreeValue(app->ctx, result);
    return JS_EXCEPTION;
  }
  return result;
}

static int app_module_ready(app_runtime *app) {
  if (JS_IsUndefined(app->module_startup)) return 1;
  JSPromiseStateEnum state = JS_PromiseState(app->ctx, app->module_startup);
  if (state == JS_PROMISE_PENDING) return 0;
  if (state == JS_PROMISE_REJECTED) {
    JS_Throw(app->ctx, JS_PromiseResult(app->ctx, app->module_startup));
    log_js_error(app->ctx);
    app->active = 0;
  }
  JS_FreeValue(app->ctx, app->module_startup);
  app->module_startup = JS_UNDEFINED;
  return app->active;
}

static app_runtime *start_worker_app(const app_manifest *manifest, struct ui *window) {
  char tar_path[256];
  app_package_path(tar_path, sizeof(tar_path), manifest->id);
  unsigned int main_size;
  char        *main_js = read_app_script(tar_path, manifest->entry, &main_size);
  if (!main_js) return NULL;

  app_runtime *app = create_app_runtime(manifest, window);
  if (!app) {
    free(main_js);
    return NULL;
  }
  app->window = *window;

  uint64_t deadline = monotonic_us() + 500000;
  JS_SetInterruptHandler(app->runtime, reload_interrupt, &deadline);
  char name[sizeof(manifest->id) + sizeof(manifest->entry) + 6];
  snprintf(name, sizeof(name), "app:%s/%s", manifest->id, manifest->entry);
  JSValue result = manifest->module ? evaluate_app_module(app, name, main_js, main_size) : JS_Eval(app->ctx, main_js, main_size, name, JS_EVAL_TYPE_GLOBAL);
  JS_SetInterruptHandler(app->runtime, NULL, NULL);
  free(main_js);

  if (JS_IsException(result)) {
    log_js_error(app->ctx);
    app->active = 0;
  } else if (manifest->module) {
    app->module_startup = result;
    app_module_ready(app);
  }
  if (!manifest->module) JS_FreeValue(app->ctx, result);
  if (app->active) return app;
  free_app(app);
  return NULL;
}

static int send_packet(int fd, const void *data, size_t size) {
  ssize_t sent;
  do {
    sent = send(fd, data, size, MSG_DONTWAIT | MSG_NOSIGNAL);
  } while (sent < 0 && errno == EINTR);
  return sent == (ssize_t)size;
}

static int receive_packet(int fd, void *data, size_t size) {
  ssize_t received;
  do {
    received = recv(fd, data, size, MSG_TRUNC);
  } while (received < 0 && errno == EINTR);
  return received == (ssize_t)size;
}

static int spawn_package_helper(pid_t *pid, int executable, int socket, int frame) {
  /* O filho herda apenas os descritores que fazem parte da ponte. */
  int control_fd = fcntl(socket, F_DUPFD_CLOEXEC, 5);
  int frame_fd = fcntl(frame, F_DUPFD_CLOEXEC, 5);
  int exec_fd = fcntl(executable, F_DUPFD_CLOEXEC, 5);
  int result = 0;
  posix_spawn_file_actions_t actions;
  if (control_fd >= 0 && frame_fd >= 0 && exec_fd >= 0 && !posix_spawn_file_actions_init(&actions)) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", exec_fd);
    char *args[] = {"hlapp-helper", NULL};
    char *env[] = {"PATH=/bin", "HOME=/home", NULL};
    result = !posix_spawn_file_actions_adddup2(&actions, control_fd, 3) &&
             !posix_spawn_file_actions_adddup2(&actions, frame_fd, 4) &&
             !posix_spawn(pid, path, &actions, NULL, args, env);
    posix_spawn_file_actions_destroy(&actions);
  }
  if (control_fd >= 0) close(control_fd);
  if (frame_fd >= 0) close(frame_fd);
  if (exec_fd >= 0) close(exec_fd);
  return result;
}

static JSValue js_start_helper(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  app_runtime *app = JS_GetRuntimeOpaque(JS_GetRuntime(ctx));
  int32_t width, height;
  if (!app || app->helper_pid || argc != 3) return JS_FALSE;
  if (JS_ToInt32(ctx, &width, argv[1]) || JS_ToInt32(ctx, &height, argv[2])) return JS_EXCEPTION;
  if (width < 1 || width > 640 || height < 1 || height > 480) return JS_FALSE;
  size_t length;
  const char *entry = JS_ToCStringLen(ctx, &length, argv[0]);
  if (!entry) return JS_EXCEPTION;
  char path[256];
  app_package_path(path, sizeof(path), app->id);
  unsigned size = 0;
  char *binary = length && length < 100 && strlen(entry) == length && !strchr(entry, '/')
                  ? read_app_script(path, entry, &size) : NULL;
  JS_FreeCString(ctx, entry);
  if (!binary) return JS_FALSE;
  int executable = memfd_create("hlapp-helper", MFD_CLOEXEC);
  FILE *output = executable >= 0 ? fdopen(executable, "wb") : NULL;
  int written = output && fwrite(binary, 1, size, output) == size && fflush(output) == 0;
  free(binary);
  char executable_path[64];
  snprintf(executable_path, sizeof(executable_path), "/proc/self/fd/%d", executable);
  int runnable = written ? open(executable_path, O_RDONLY | O_CLOEXEC) : -1;
  if (output) fclose(output);
  else if (executable >= 0) close(executable);
  int frame = runnable >= 0 ? memfd_create("hlapp-surface", MFD_CLOEXEC) : -1;
  size_t bytes = (size_t)width * height * 4;
  void *pixels = MAP_FAILED;
  if (frame >= 0 && !ftruncate(frame, bytes)) pixels = mmap(NULL, bytes, PROT_READ, MAP_SHARED, frame, 0);
  int pair[2] = {-1, -1};
  int started = pixels != MAP_FAILED && !socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) &&
                spawn_package_helper(&app->helper_pid, runnable, pair[1], frame);
  if (runnable >= 0) close(runnable);
  if (frame >= 0) close(frame);
  if (pair[1] >= 0) close(pair[1]);
  if (!started) {
    if (pair[0] >= 0) close(pair[0]);
    if (pixels != MAP_FAILED) munmap(pixels, bytes);
    return JS_FALSE;
  }
  app->helper_socket = pair[0];
  app->helper_frame = pixels;
  app->helper_size = bytes;
  return JS_TRUE;
}

static JSValue js_step_helper(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  app_runtime *app = JS_GetRuntimeOpaque(JS_GetRuntime(ctx));
  uint32_t keys;
  if (!app || !app->helper_pid || argc != 1) return JS_FALSE;
  if (JS_ToUint32(ctx, &keys, argv[0])) return JS_EXCEPTION;
  JSValue frame = JS_NULL;
  /* O filho só escreve após um pedido; a resposta transfere a posse do quadro. */
  if (app->helper_pending) {
    unsigned char reply;
    ssize_t count = recv(app->helper_socket, &reply, sizeof(reply), MSG_DONTWAIT | MSG_TRUNC);
    if (count < 0 && (errno == EAGAIN || errno == EINTR)) return JS_UNDEFINED;
    if (count != sizeof(reply) || reply != 1) return JS_FALSE;
    app->helper_pending = 0;
    frame = JS_NewArrayBufferCopy(ctx, app->helper_frame, app->helper_size);
    if (JS_IsException(frame)) return frame;
  }
  if (!send_packet(app->helper_socket, &keys, sizeof(keys))) {
    JS_FreeValue(ctx, frame);
    return JS_FALSE;
  }
  app->helper_pending = 1;
  return frame;
}

static const JSCFunctionListEntry process_exports[] = {
  JS_CFUNC_DEF("spawnNative", 3, js_start_helper),
  JS_CFUNC_DEF("stepNative", 1, js_step_helper),
  JS_CFUNC_DEF("drawFrame", 7, js_image_draw),
};

static int init_process_module(JSContext *ctx, JSModuleDef *module) {
  return JS_SetModuleExportList(ctx, module, process_exports, sizeof(process_exports) / sizeof(*process_exports));
}

JSModuleDef *load_app_process_module(JSContext *ctx, const char *name) {
  JSModuleDef *module = JS_NewCModule(ctx, name, init_process_module);
  if (!module || JS_AddModuleExportList(ctx, module, process_exports, sizeof(process_exports) / sizeof(*process_exports)) < 0) return NULL;
  return module;
}

static int worker_event(app_runtime *app, const struct app_event *event) {
  /* Desenhar uma tela cheia em ARM32 leva dezenas de ms; 100 ms
     interrompia o tick no meio e derrubava o app. */
  uint64_t deadline = monotonic_us() + (event->phase == APP_BACKGROUND_TICK ? 25000 : 400000);
  JS_SetInterruptHandler(app->runtime, reload_interrupt, &deadline);
  if (event->phase == 4 || event->phase == APP_BACKGROUND_TICK) native_modules_pump(app->ctx);
  int handled = 0;
  if (app_module_ready(app) && app->active && event->phase != APP_BACKGROUND_TICK) {
    JSValue scope   = JS_IsUndefined(app->module_namespace) ? JS_GetGlobalObject(app->ctx) : JS_DupValue(app->ctx, app->module_namespace);
    JSValue handler = JS_GetPropertyStr(app->ctx, scope, "onTouch");
    JS_FreeValue(app->ctx, scope);
    if (JS_IsFunction(app->ctx, handler)) {
      JSValue args[] = {JS_NewInt32(app->ctx, event->phase), JS_NewInt32(app->ctx, event->x), JS_NewInt32(app->ctx, event->y)};
      JSValue result = JS_Call(app->ctx, handler, JS_UNDEFINED, 3, args);
      if (JS_IsException(result)) {
        log_js_error(app->ctx);
        app->active = 0;
      } else
        handled = JS_IsBool(result) && JS_ToBool(app->ctx, result);
      JS_FreeValue(app->ctx, result);
    } else if (JS_IsException(handler)) {
      log_js_error(app->ctx);
      app->active = 0;
    }
    JS_FreeValue(app->ctx, handler);
  }
  JS_SetInterruptHandler(app->runtime, NULL, NULL);
  return handled;
}

static int reply_to_system(app_runtime *app, int handled) {
  struct app_reply reply   = {app->active, handled, app->bar_color, app->window.dirty_top, app->window.dirty_bottom};
  app->window.dirty_top    = app->window.mode->yres;
  app->window.dirty_bottom = 0;
  return send_packet(WORKER_CONTROL, &reply, sizeof(reply));
}

int app_worker_main(void) {
  DIR *fds = opendir("/proc/self/fd");
  if (!fds) return 1;
  struct dirent *entry;
  while ((entry = readdir(fds))) {
    int fd = atoi(entry->d_name);
    if (fd >= 3 && fd != dirfd(fds) && fd != WORKER_CONTROL && fd != WORKER_FRAME) close(fd);
  }
  closedir(fds);
  if (fcntl(WORKER_CONTROL, F_SETFD, FD_CLOEXEC) < 0) return 1;
  g_kmsg       = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
  settings_dir = open(SETTINGS_PATH, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

  struct app_launch launch;
  if (!receive_packet(WORKER_CONTROL, &launch, sizeof(launch))) return 1;
  prctl(PR_SET_NAME, launch.manifest.id, 0, 0, 0);
  unsigned char *pixels = mmap(NULL, launch.frame_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, WORKER_FRAME, 0);
  close(WORKER_FRAME);
  if (pixels == MAP_FAILED) return 1;
  struct ui window = {
    .mode         = &launch.mode,
    .stride       = launch.stride,
    .frame_bytes  = launch.frame_bytes,
    .pixels       = pixels,
    .dirty_top    = APP_STATUS_HEIGHT,
    .dirty_bottom = launch.mode.yres - APP_DOCK_HEIGHT,
  };
  app_runtime *app = start_worker_app(&launch.manifest, &window);
  if (!app) return 1;
  struct app_event event;
  int              connected = reply_to_system(app, 0);
  while (connected && app->active && receive_packet(WORKER_CONTROL, &event, sizeof(event))) {
    int handled = worker_event(app, &event);
    connected   = reply_to_system(app, handled);
  }
  free_app(app);
  return 0;
}

static int receive_reply(app_process *app, int timeout) {
  struct pollfd control = {.fd = app->control, .events = POLLIN};
  int           ready;
  do {
    ready = poll(&control, 1, timeout);
  } while (ready < 0 && errno == EINTR);
  struct app_reply reply;
  if (ready <= 0 || !(control.revents & POLLIN) || !receive_packet(app->control, &reply, sizeof(reply))) {
    app->active = 0;
    return 0;
  }
  app->active    = reply.active;
  app->bar_color = reply.bar_color;
  if (reply.dirty_top < app->window.dirty_top) app->window.dirty_top = reply.dirty_top;
  if (reply.dirty_bottom > app->window.dirty_bottom) app->window.dirty_bottom = reply.dirty_bottom;
  return reply.handled;
}

static void free_process(app_process *app) {
  close(app->control);
  if (app->pid > 0) {
    // Also stop and reap any curl or image decoder children adopted by PID 1.
    kill(-app->pid, SIGKILL);
    while (waitpid(-app->pid, NULL, 0) >= 0 || errno == EINTR) {
    }
  }
  if (app->window.pixels != MAP_FAILED) munmap(app->window.pixels, app->window.frame_bytes);
  free(app);
}

static int spawn_worker(app_process *app, int control, int frame) {
  int                        child_control = fcntl(control, F_DUPFD_CLOEXEC, WORKER_FRAME + 1);
  int                        child_frame   = fcntl(frame, F_DUPFD_CLOEXEC, WORKER_FRAME + 1);
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t          attributes;
  int                        spawned = 0;
  if (child_control >= 0 && child_frame >= 0 && !posix_spawn_file_actions_init(&actions)) {
    if (!posix_spawnattr_init(&attributes)) {
      char *args[] = {"/init", "--app-worker", NULL};
      char *env[]  = {"PATH=/bin", "TMPDIR=/tmp", NULL};
      spawned      = !posix_spawn_file_actions_adddup2(&actions, child_control, WORKER_CONTROL) && !posix_spawn_file_actions_adddup2(&actions, child_frame, WORKER_FRAME) && !posix_spawnattr_setpgroup(&attributes, 0) &&
                     !posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP) && !posix_spawn(&app->pid, args[0], &actions, &attributes, args, env);
      posix_spawnattr_destroy(&attributes);
    }
    posix_spawn_file_actions_destroy(&actions);
  }
  if (child_control >= 0) close(child_control);
  if (child_frame >= 0) close(child_frame);
  return spawned;
}

int run_app(const app_manifest *manifest, struct ui *menu) {
  int slot = -1;
  for (int i = 0; i < APP_WINDOW_LIMIT; i++) {
    app_process *window = app_state.windows[i];
    if (window && !strcmp(window->id, manifest->id)) {
      app_state.current = window;
      window->window.dirty_top = APP_STATUS_HEIGHT;
      window->window.dirty_bottom = menu->mode->yres - APP_DOCK_HEIGHT;
      return 1;
    }
    if (!window && slot < 0) slot = i;
  }
  if (slot < 0) return 0;
  app_process *app = calloc(1, sizeof(*app));
  if (!app) return 0;
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) < 0) {
    free(app);
    return 0;
  }
  app->control             = pair[0];
  app->window              = *menu;
  app->window.dirty_top    = APP_STATUS_HEIGHT;
  app->window.dirty_bottom = menu->mode->yres - APP_DOCK_HEIGHT;
  app->window.pixels       = MAP_FAILED;
  int frame                = memfd_create("hello-app-window", MFD_CLOEXEC);
  if (frame >= 0 && !ftruncate(frame, menu->frame_bytes)) app->window.pixels = mmap(NULL, menu->frame_bytes, PROT_READ, MAP_SHARED, frame, 0);
  int spawned = app->window.pixels != MAP_FAILED && spawn_worker(app, pair[1], frame);
  close(pair[1]);
  if (frame >= 0) close(frame);
  struct app_launch launch = {.manifest = *manifest, .mode = *menu->mode, .stride = menu->stride, .frame_bytes = menu->frame_bytes};
  if (spawned && send_packet(app->control, &launch, sizeof(launch))) receive_reply(app, 1000);
  if (!app->active) {
    free_process(app);
    return 0;
  }
  snprintf(app->id, sizeof(app->id), "%s", manifest->id);
  snprintf(app->name, sizeof(app->name), "%s", manifest->name);
  app_state.current = app_state.windows[slot] = app;
  return 1;
}

// Para o aplicativo ativo e libera seus recursos
void stop_app(void) {
  if (app_state.current) close_app(app_state.current->id);
}

void suspend_app(void) {
  app_state.current = NULL;
}

int close_app(const char *id) {
  for (int i = 0; i < APP_WINDOW_LIMIT; i++) {
    app_process *app = app_state.windows[i];
    if (!app || strcmp(app->id, id)) continue;
    if (app == app_state.current) suspend_app();
    app_state.windows[i] = NULL;
    free_process(app);
    return 1;
  }
  return 0;
}

void close_all_apps(void) {
  for (int i = 0; i < APP_WINDOW_LIMIT; i++)
    if (app_state.windows[i]) close_app(app_state.windows[i]->id);
}

JSValue list_open_apps(JSContext *ctx) {
  JSValue list = JS_NewArray(ctx);
  if (JS_IsException(list)) return list;
  unsigned index = 0;
  for (int i = 0; i < APP_WINDOW_LIMIT; i++) {
    app_process *app = app_state.windows[i];
    if (!app) continue;
    JSValue info = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, info, "id", JS_NewString(ctx, app->id));
    JS_SetPropertyStr(ctx, info, "name", JS_NewString(ctx, app->name));
    JS_SetPropertyStr(ctx, info, "pid", JS_NewInt32(ctx, app->pid));
    JS_SetPropertyUint32(ctx, list, index++, info);
  }
  return list;
}

static int send_app_event(app_process *app, int phase, int x, int y) {
  if (!app->active) return 0;
  struct app_event event = {phase, x, y};
  if (send_packet(app->control, &event, sizeof(event))) return receive_reply(app, 200);
  app->active = 0;
  return 0;
}

void pump_background_apps(void) {
  for (int i = 0; i < APP_WINDOW_LIMIT; i++) {
    app_process *app = app_state.windows[i];
    if (!app || app == app_state.current) continue;
    send_app_event(app, APP_BACKGROUND_TICK, 0, 0);
    if (!app->active) close_app(app->id);
  }
}

void draw_active_app(struct ui *menu) {
  if (!app_state.current) return;
  struct ui *window = &app_state.current->window;
  int        top    = window->dirty_top > APP_STATUS_HEIGHT ? window->dirty_top : APP_STATUS_HEIGHT;
  int        limit  = (int)menu->mode->yres - APP_DOCK_HEIGHT;
  int        bottom = window->dirty_bottom < limit ? window->dirty_bottom : limit;
  if (bottom <= top) return;
  if (menu->copy_from) {
    ui_copy_rows(menu, menu->pixels, menu->copy_from, menu->sync_top, menu->sync_bottom);
    menu->copy_from = NULL;
  }
  ui_copy_rows(menu, menu->pixels, window->pixels, top, bottom);
  if (top < menu->dirty_top) menu->dirty_top = top;
  if (bottom > menu->dirty_bottom) menu->dirty_bottom = bottom;
  window->dirty_top    = menu->mode->yres;
  window->dirty_bottom = 0;
}

// Send touch event to active app
int app_touch(int phase, int x, int y) {
  return app_state.current ? send_app_event(app_state.current, phase, x, y) : 0;
}

// Initialize apps system
void apps_init(void) {
  scan_apps();
}

// Install app from TAR file
int install_app(const char *tar_path) {
  // Validate TAR
  app_manifest test = {0};
  if (!read_tar_manifest(tar_path, &test)) return 0;
  unsigned int script_size;
  char        *script = read_app_script(tar_path, test.entry, &script_size);
  if (!script) return 0;
  free(script);

  // Copy to apps directory
  char dest[256];
  snprintf(dest, sizeof(dest), "%s/%s.hlapp", APPS_DIR, test.id);

  FILE *src      = open_package(tar_path);
  char  staged[] = APPS_DIR "/.upload-XXXXXX";
  int   fd       = src ? mkstemp(staged) : -1;
  FILE *dst      = fd >= 0 ? fdopen(fd, "wb") : NULL;
  if (!src || !dst) {
    if (src) fclose(src);
    if (fd >= 0) {
      close(fd);
      unlink(staged);
    }
    return 0;
  }

  char   buffer[4096];
  size_t n;
  int    ok = 1;
  while ((n = fread(buffer, 1, sizeof(buffer), src)) > 0) {
    if (fwrite(buffer, 1, n, dst) != n) {
      ok = 0;
      break;
    }
  }

  pthread_mutex_lock(&app_state.catalog_lock);
  ok = ok && !ferror(src) && fflush(dst) == 0 && fsync(fd) == 0;
  fclose(src);
  if (fclose(dst) != 0) ok = 0;
  ok = ok && rename(staged, dest) == 0;
  if (ok) {
    free(app_state.catalog);
    app_state.catalog = NULL;
    app_state.catalog_count = 0;
    scan_apps();
  }
  pthread_mutex_unlock(&app_state.catalog_lock);
  if (!ok) unlink(staged);

  return ok;
}
