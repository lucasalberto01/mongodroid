#ifndef HELLO_STORAGE_FILES_H
#define HELLO_STORAGE_FILES_H

#include "quickjs.h"

int file_component(const char *name);
int files_directory(const char *path);
JSValue js_files(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
