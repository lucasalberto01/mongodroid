#ifndef HELLO_SYSTEM_TOUCH_METRICS_H
#define HELLO_SYSTEM_TOUCH_METRICS_H

#include <stdatomic.h>

enum { TOUCH_BUCKET_US = 2000, TOUCH_BUCKET_COUNT = 33 };
struct touch_latency {
  atomic_uint peak_us;
  atomic_uint buckets[TOUCH_BUCKET_COUNT];
};
extern struct touch_latency touch_queue, touch_pan;
extern atomic_uint          touch_coalesced;
extern atomic_int           touch_monotonic;

#endif
