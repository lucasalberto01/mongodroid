#ifndef HELLO_SYSTEM_CPU_H
#define HELLO_SYSTEM_CPU_H

#include "quickjs.h"

void cpu_init(void);
JSValue js_cpu_profile(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
