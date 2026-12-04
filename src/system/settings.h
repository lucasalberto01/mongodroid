#ifndef HELLO_SYSTEM_SETTINGS_H
#define HELLO_SYSTEM_SETTINGS_H

#include "quickjs.h"

#define CACHE_MOUNT_PATH "/mongodroid-cache"
#define SETTINGS_PATH CACHE_MOUNT_PATH "/mongodroid"
#define DATA_PATH "/data/mongodroid"

extern int settings_dir;

void settings_mount(void);
void data_mount(void);
int settings_read(const char *name, char *buffer, size_t capacity);
int settings_write(const char *name, const char *value);
JSValue js_note_storage(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
