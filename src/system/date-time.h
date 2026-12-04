#ifndef HELLO_SYSTEM_DATE_TIME_H
#define HELLO_SYSTEM_DATE_TIME_H

#include "quickjs.h"

int current_clock_state(void);
int start_clock_sync(void);
JSValue js_clock_sync(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_clock_state(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_set_clock(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
