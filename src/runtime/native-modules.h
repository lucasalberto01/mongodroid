#ifndef HELLO_RUNTIME_NATIVE_MODULES_H
#define HELLO_RUNTIME_NATIVE_MODULES_H

#include "quickjs.h"

int register_native_modules(JSContext *ctx);
void native_modules_pump(JSContext *ctx);
void native_modules_close(JSContext *ctx);

#endif
