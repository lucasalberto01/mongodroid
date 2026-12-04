#ifndef HELLO_SYSTEM_POWER_H
#define HELLO_SYSTEM_POWER_H

#include "quickjs.h"

#define BATTERY_SYSFS "/sys/class/power_supply/battery/"

void power_property(JSContext *ctx, JSValue object, const char *key, const char *path, int numeric);
JSValue js_power_details(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
