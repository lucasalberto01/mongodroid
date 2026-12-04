#ifndef HELLO_SYSTEM_MONITOR_H
#define HELLO_SYSTEM_MONITOR_H

#include "quickjs.h"

JSValue js_monitor_snapshot(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
