#ifndef HELLO_RUNTIME_APPS_H
#define HELLO_RUNTIME_APPS_H

#include "graphics/framebuffer.h"
#include <pthread.h>
#include <sys/types.h>

enum { APP_STATUS_HEIGHT = 60, APP_DOCK_HEIGHT = 76, APP_WINDOW_LIMIT = 4 };
enum { APP_PACKAGE_LIMIT = 32 * 1024 * 1024 };
JSModuleDef *load_app_process_module(JSContext *ctx, const char *name);

// App manifest structure
typedef struct {
  char          id[64];
  char          name[64];
  char          entry[128];     // main.js path
  char          icon[100];      // optional root-level 32x32 PNG asset
  unsigned char icon_rgba[32 * 32 * 4];
  uint32_t      tile_color;
  int           icon_loaded;
  int           tile_color_set;
  int           loaded;
  int           module;
} app_manifest;

typedef struct app_process {
  char       id[64];
  char       name[64];
  struct ui  window;
  pid_t      pid;
  int        control;
  int        active;
  int        bar_color;
  uint64_t   last_activity;
  uint64_t   timeout;
} app_process;

struct app_state {
  app_manifest *catalog;
  int catalog_count;
  pthread_mutex_t catalog_lock;
  /* Window state is owned by the UI thread. */
  app_process *current;
  app_process *windows[APP_WINDOW_LIMIT];
};

extern struct app_state app_state;
int install_app(const char *tar_path);

int get_app_count(void);
app_manifest *get_app(int index);
int run_app(const app_manifest *manifest, struct ui *menu);
void stop_app(void);
void close_all_apps(void);
void suspend_app(void);
int close_app(const char *id);
JSValue list_open_apps(JSContext *ctx);
void pump_background_apps(void);
void draw_active_app(struct ui *menu);
int app_touch(int phase, int x, int y);
void apps_init(void);
int app_worker_main(void);

#endif
