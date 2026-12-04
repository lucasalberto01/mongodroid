#include "platform.h"
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int g_kmsg = -1;

void klog(const char *s) {
  if (g_kmsg >= 0) {
    write(g_kmsg, s, (long)strlen(s));
  }
}

void klog_status(const char *what, long ret) {
  klog(what);
  if (ret < 0)
    klog(" FAILED\r\n");
  else
    klog(" OK\r\n");
}

void klog_hex(const char *label, unsigned long v) {
  char         b[24];
  const char  *hx = "0123456789ABCDEF";
  unsigned int i, n = 0;
  unsigned int ln = strlen(label);
  if (g_kmsg >= 0) write(g_kmsg, label, (long)ln);
  b[n++] = '0';
  b[n++] = 'x';
  for (i = 0; i < 8; i++) b[n++] = hx[(v >> ((7 - i) * 4)) & 0xF];
  b[n++] = '\r';
  b[n++] = '\n';
  if (g_kmsg >= 0) write(g_kmsg, b, (long)n);
}

int write_str_file(const char *path, const char *val) {
  int fd = (int)open(path, O_WRONLY, 0);
  if (fd < 0) return 0;
  long length  = strlen(val);
  long written = write(fd, val, length);
  close(fd);
  return written == length;
}

void sleep_ms50(void) {
  struct timespec ts;
  ts.tv_sec  = 0;
  ts.tv_nsec = 50000000L; /* 50 ms */
  nanosleep(&ts, 0);
}

void sleep_forever(void) {
  const struct timespec pause = {.tv_sec = 5};
  for (;;) nanosleep(&pause, NULL);
}

uint64_t monotonic_us(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

/* Only the UI thread updates the peaks; USB reads them asynchronously. */
void log_js_error(JSContext *ctx) {
  JSValue     error = JS_GetException(ctx);
  const char *text  = JS_ToCString(ctx, error);
  klog("HELLO_INIT: QuickJS UI error: ");
  if (text) {
    klog(text);
    JS_FreeCString(ctx, text);
  }
  klog("\n");
  JS_FreeValue(ctx, error);
}

int reload_interrupt(JSRuntime *runtime, void *opaque) {
  return monotonic_us() >= *(const uint64_t *)opaque;
}
