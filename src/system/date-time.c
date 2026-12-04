#include "date-time.h"
#include "network/wifi.h"
#include "system/platform.h"
#include <errno.h>
#include <pthread.h>
#include <spawn.h>
#include <stdatomic.h>
#include <sys/wait.h>
#include <time.h>

enum { CLOCK_IDLE, CLOCK_SYNCING, CLOCK_SYNCED, CLOCK_SYNC_FAILED, CLOCK_MANUAL };
static atomic_int clock_state;
static pthread_mutex_t clock_lock = PTHREAD_MUTEX_INITIALIZER;

static void *clock_sync_worker(void *unused) {
    char *argv[] = {"/bin/busybox", "timeout", "30", "/bin/busybox", "ntpd",
                   "-n", "-q", "-p", "time.cloudflare.com", "-p", "pool.ntp.org", NULL};
    char *env[] = {"PATH=/bin", NULL};
    pid_t child;
    int ok = 0;
    if (posix_spawn(&child, argv[0], NULL, NULL, argv, env) == 0) {
        int status;
        pid_t result;
        do { result = waitpid(child, &status, 0); } while (result < 0 && errno == EINTR);
        ok = result == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    atomic_store(&clock_state, ok ? CLOCK_SYNCED : CLOCK_SYNC_FAILED);
    klog(ok ? "HELLO_INIT: NTP synchronized\n" : "HELLO_INIT: NTP synchronization failed\n");
    return NULL;
}

int start_clock_sync(void) {
    pthread_mutex_lock(&clock_lock);
    int started = atomic_load(&clock_state) == CLOCK_SYNCING;
    if (!started) {
        pthread_t worker;
        atomic_store(&clock_state, CLOCK_SYNCING);
        started = pthread_create(&worker, NULL, clock_sync_worker, NULL) == 0;
        if (started) pthread_detach(worker);
        else atomic_store(&clock_state, CLOCK_SYNC_FAILED);
    }
    pthread_mutex_unlock(&clock_lock);
    return started;
}

JSValue js_clock_sync(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    char address[INET_ADDRSTRLEN];
    return JS_NewBool(ctx, atomic_load(&wifi_status) == 1 &&
                      atomic_load(&connection_state) == 2 && wlan_ipv4(address) &&
                      start_clock_sync());
}

int current_clock_state(void) {
    return atomic_load(&clock_state);
}

JSValue js_clock_state(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    return JS_NewInt32(ctx, current_clock_state());
}

JSValue js_set_clock(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    double seconds;
    if (argc != 1) return JS_FALSE;
    if (JS_ToFloat64(ctx, &seconds, argv[0])) return JS_EXCEPTION;
    /* Stay within the realtime range of the stock ARM32 kernel. */
    if (!(seconds >= 0 && seconds <= INT32_MAX)) return JS_FALSE;
    struct timespec stamp = {.tv_sec = (time_t)seconds};
    pthread_mutex_lock(&clock_lock);
    int ok = atomic_load(&clock_state) != CLOCK_SYNCING &&
             clock_settime(CLOCK_REALTIME, &stamp) == 0;
    if (ok) atomic_store(&clock_state, CLOCK_MANUAL);
    pthread_mutex_unlock(&clock_lock);
    return JS_NewBool(ctx, ok);
}
