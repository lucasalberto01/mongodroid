#ifndef HELLO_SYSTEM_PLATFORM_H
#define HELLO_SYSTEM_PLATFORM_H

#include "quickjs.h"
#include <stdint.h>

typedef unsigned int   u32;
typedef int            s32;
typedef unsigned short u16;

extern int g_kmsg;

void klog(const char *s);
void klog_status(const char *what, long ret);
void klog_hex(const char *label, unsigned long v);
int write_str_file(const char *path, const char *val);
void sleep_ms50(void);
void sleep_forever(void);
uint64_t monotonic_us(void);
void log_js_error(JSContext *ctx);
int reload_interrupt(JSRuntime *runtime, void *opaque);

#endif
