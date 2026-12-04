#include "serial.h"
#include "network/wifi.h"
#include "runtime/apps.h"
#include "system/date-time.h"
#include "system/platform.h"
#include "system/settings.h"
#include "system/touch-metrics.h"
#include "ui/controller.h"
#include "usb/storage.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <dirent.h>
#include <termios.h>

#define USB_CONFIG "/sys/kernel/config"
#define USB_GADGET USB_CONFIG "/usb_gadget/hello"
#define UI_UPLOAD_LIMIT 131072
#define EXEC_OUTPUT_LIMIT 65536
#define EXEC_TIMEOUT_MS 30000

pthread_mutex_t ui_upload_lock = PTHREAD_MUTEX_INITIALIZER;
char *ui_upload;
size_t ui_upload_size;

static int usb_acm_setup(void) {
    if (mount("configfs", USB_CONFIG, "configfs", 0, NULL) < 0 && errno != EBUSY)
        return 0;
    if (mkdir(USB_GADGET, 0755) < 0 ||
        !write_str_file(USB_GADGET "/idVendor", "0x1d6b\n") ||
        !write_str_file(USB_GADGET "/idProduct", "0x0104\n") ||
        !write_str_file(USB_GADGET "/bDeviceClass", "0x02\n") ||
        mkdir(USB_GADGET "/strings/0x409", 0755) < 0 ||
        !write_str_file(USB_GADGET "/strings/0x409/product", "Mongodroid Serial\n") ||
        mkdir(USB_GADGET "/configs/c.1", 0755) < 0 ||
        mkdir(USB_GADGET "/functions/acm.usb0", 0755) < 0 ||
        symlink(USB_GADGET "/functions/acm.usb0", USB_GADGET "/configs/c.1/acm.usb0") < 0)
        return 0;
    return 1;
}

static int usb_composite_setup(void) {
    return storage_gadget_setup() &&
           write_str_file(USB_GADGET "/bDeviceClass", "0xef\n") &&
           write_str_file(USB_GADGET "/bDeviceSubClass", "0x02\n") &&
           write_str_file(USB_GADGET "/bDeviceProtocol", "0x01\n") &&
           write_str_file(USB_GADGET "/strings/0x409/serialnumber", "HELLOA01QDISK\n");
}

static int usb_acm_bind(void) {
    DIR *controllers = opendir("/sys/class/udc");
    if (!controllers) return 0;
    int bound = 0;
    struct dirent *entry;
    while ((entry = readdir(controllers))) {
        if (entry->d_name[0] == '.') continue;
        if (write_str_file(USB_GADGET "/UDC", entry->d_name)) {
            bound = 1;
            break;
        }
    }
    closedir(controllers);
    return bound;
}

static void usb_reply(int fd, const char *reply) {
    size_t remaining = strlen(reply);
    while (remaining) {
        struct pollfd output = {.fd = fd, .events = POLLOUT};
        if (poll(&output, 1, 250) <= 0 || !(output.revents & POLLOUT)) return;
        ssize_t count = write(fd, reply, remaining);
        if (count <= 0) return;
        reply += count;
        remaining -= count;
    }
}

static unsigned int touch_percentile(const unsigned int *buckets, uint64_t total, unsigned int percentile) {
    if (!total) return 0;
    uint64_t rank = (total * percentile + 99) / 100;
    for (unsigned int i = 0; i < TOUCH_BUCKET_COUNT - 1; i++) {
        if (rank <= buckets[i]) {
            return (i + 1) * TOUCH_BUCKET_US;
        }
        rank -= buckets[i];
    }
    return 0; /* Samples in the overflow bucket have no upper bound. */
}

static void touch_summary(const struct touch_latency *metric, char *text, size_t size) {
    unsigned int buckets[TOUCH_BUCKET_COUNT];
    uint64_t total = 0;
    for (unsigned int i = 0; i < TOUCH_BUCKET_COUNT; i++) {
        buckets[i] = atomic_load_explicit(&metric->buckets[i], memory_order_relaxed);
        total += buckets[i];
    }
    snprintf(text, size, "%llu,%u,%u,%u", (unsigned long long)total,
            touch_percentile(buckets, total, 50), touch_percentile(buckets, total, 95),
            atomic_load(&metric->peak_us));
}

static int usb_upload_ui(int fd, size_t size) {
    char *script = malloc(size + 1);
    if (!script) {
        usb_reply(fd, "ERR no memory\n");
        return 1;
    }
    usb_reply(fd, "READY\n");
    size_t offset = 0;
    while (offset < size) {
        struct pollfd input = {.fd = fd, .events = POLLIN};
        if (poll(&input, 1, 2000) <= 0 || !(input.revents & POLLIN)) break;
        ssize_t count = read(fd, script + offset, size - offset);
        if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (count <= 0) break;
        offset += count;
    }
    if (offset != size) {
        free(script);
        usb_reply(fd, "ERR incomplete upload\n");
        return 0;
    }
    script[size] = '\0';
    pthread_mutex_lock(&ui_upload_lock);
    free(ui_upload);
    ui_upload = script;
    ui_upload_size = size;
    pthread_mutex_unlock(&ui_upload_lock);
    usb_reply(fd, "OK UI staged\n");
    return 1;
}

static void usb_cpu_policy(int fd) {
    const char *root = "/sys/devices/system/cpu/cpufreq";
    const char *fields[] = {"related_cpus", "scaling_governor", "scaling_min_freq",
                            "scaling_max_freq", "scaling_cur_freq", "cpuinfo_max_freq",
                            "scaling_available_governors"};
    unsigned int count = 0;
    DIR *directory = opendir(root);
    if (directory) {
        struct dirent *entry;
        while ((entry = readdir(directory))) {
            unsigned int policy;
            char extra;
            if (sscanf(entry->d_name, "policy%u%c", &policy, &extra) != 1) continue;
            count++;
            for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
                char path[128], value[128] = "--", reply[208];
                snprintf(path, sizeof(path), "%s/policy%u/%s", root, policy, fields[i]);
                FILE *file = fopen(path, "r");
                if (file) {
                    if (fgets(value, sizeof(value), file)) value[strcspn(value, "\r\n")] = '\0';
                    fclose(file);
                }
                snprintf(reply, sizeof(reply), "policy%u %s=%s\n", policy, fields[i], value);
                usb_reply(fd, reply);
            }
        }
        closedir(directory);
    }
    usb_reply(fd, count ? "OK END\n" : "ERR no CPU policies\n");
}

/* Executa um comando pelo busybox e devolve a saída pela serial.
   Serve para diagnóstico e para preparar o Alpine sem outro canal. */
static void usb_exec(int fd, const char *command) {
    int pipe_fds[2];
    if (pipe2(pipe_fds, O_CLOEXEC) < 0) {
        usb_reply(fd, "ERR pipe\n");
        return;
    }
    posix_spawn_file_actions_t actions;
    pid_t child = -1;
    int started = 0;
    if (!posix_spawn_file_actions_init(&actions)) {
        char *args[] = {"/bin/busybox", "sh", "-c", (char *)command, NULL};
        char *env[] = {"PATH=/bin:/sbin", "HOME=/home", "TERM=dumb", NULL};
        started = !posix_spawn_file_actions_adddup2(&actions, pipe_fds[1], STDOUT_FILENO) &&
                  !posix_spawn_file_actions_adddup2(&actions, pipe_fds[1], STDERR_FILENO) &&
                  !posix_spawn(&child, args[0], &actions, NULL, args, env);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(pipe_fds[1]);
    if (!started) {
        close(pipe_fds[0]);
        usb_reply(fd, "ERR spawn\n");
        return;
    }
    size_t total = 0;
    uint64_t deadline = monotonic_us() + (uint64_t)EXEC_TIMEOUT_MS * 1000;
    char buffer[1024];
    for (;;) {
        int left = (int)((deadline - monotonic_us()) / 1000);
        if (left <= 0) break;
        struct pollfd input = {.fd = pipe_fds[0], .events = POLLIN};
        int ready = poll(&input, 1, left);
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) break;
        ssize_t count = read(pipe_fds[0], buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        if (total + (size_t)count > EXEC_OUTPUT_LIMIT) count = (ssize_t)(EXEC_OUTPUT_LIMIT - total);
        if (count > 0) write(fd, buffer, (size_t)count);
        total += (size_t)count;
        if (total >= EXEC_OUTPUT_LIMIT) break;
    }
    close(pipe_fds[0]);
    /* Encerra o comando se ele ainda estiver rodando após o limite. */
    int status = 0;
    if (waitpid(child, &status, WNOHANG) == 0) {
        kill(child, SIGKILL);
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
        usb_reply(fd, "\nOK TIMEOUT\n");
        return;
    }
    char reply[32];
    snprintf(reply, sizeof(reply), "\nOK %d\n", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    usb_reply(fd, reply);
}

static void usb_command(int fd, const char *line, size_t length) {
    if (length && line[length - 1] == '\r') length--;
    if (length == 4 && !memcmp(line, "ping", length)) {
        usb_reply(fd, "PONG\n");
    } else if (length > 5 && !memcmp(line, "exec ", 5)) {
        char command[512];
        size_t size = length - 5 < sizeof(command) - 1 ? length - 5 : sizeof(command) - 1;
        memcpy(command, line + 5, size);
        command[size] = '\0';
        usb_exec(fd, command);
    } else if (length == 3 && !memcmp(line, "cpu", length)) {
        usb_cpu_policy(fd);
    } else if (length == 5 && !memcmp(line, "clock", length)) {
        char reply[96];
        snprintf(reply, sizeof(reply), "OK epoch=%lld sync=%d\n",
                 (long long)time(NULL), current_clock_state());
        usb_reply(fd, reply);
    } else if (length == 5 && !memcmp(line, "touch", length)) {
        char reply[256], queue[64], pan[64];
        touch_summary(&touch_queue, queue, sizeof(queue));
        touch_summary(&touch_pan, pan, sizeof(pan));
        snprintf(reply, sizeof(reply),
                 "OK monotonic=%d samples_p50_p95_peak_us queue=%s pan=%s coalesced=%u\n",
                 atomic_load(&touch_monotonic), queue, pan, atomic_load(&touch_coalesced));
        usb_reply(fd, reply);
    } else if (length == 9 && !memcmp(line, "reload-ui", length)) {
        int applied = usb_apply_staged_ui(3000);
        usb_reply(fd, applied > 0 ? "OK UI applied\n" :
                      applied < 0 ? "ERR no UI staged\n" : "ERR UI reload failed\n");
    } else if (length == 4 && !memcmp(line, "apps", length)) {
        usb_reply(fd, "OK apps\n");
        pthread_mutex_lock(&app_state.catalog_lock);
        for (int i = 0; i < app_state.catalog_count; i++) {
            const app_manifest *app = &app_state.catalog[i];
            char reply[256];
            snprintf(reply, sizeof(reply), "app %s \"%s\" %s\n",
                     app->id, app->name, app->entry);
            usb_reply(fd, reply);
        }
        pthread_mutex_unlock(&app_state.catalog_lock);
        usb_reply(fd, "OK END\n");
    } else if (length == 7 && !memcmp(line, "storage", length)) {
        char reply[96];
        snprintf(reply, sizeof(reply), "OK storage %s phone=%s step=%d errno=%d\n",
                 storage_state_value() ? "on" : "off",
                 storage_phone_mount() ? "mounted" : "detached",
                 atomic_load(&storage_failure), atomic_load(&storage_errno));
        usb_reply(fd, reply);
    } else if ((length == 10 && !memcmp(line, "storage-on", length)) ||
               (length == 11 && !memcmp(line, "storage-off", length))) {
        int enabled = length == 10;
        if (storage_set_mode(enabled)) {
            usb_reply(fd, enabled ? "OK storage on\n" : "OK storage off\n");
        } else {
            char reply[96];
            snprintf(reply, sizeof(reply), "ERR storage %s failed step=%d errno=%d\n",
                     enabled ? "on" : "off", atomic_load(&storage_failure), atomic_load(&storage_errno));
            usb_reply(fd, reply);
        }
    } else if (length == 8 && !memcmp(line, "recovery", length)) {
        usb_reply(fd, "OK rebooting into TWRP\n");
        sync();
        syscall(SYS_reboot, 0xfee1dead, 672274793, 0xa1b2c3d4, "recovery");
    } else if (length == 6 && !memcmp(line, "reboot", length)) {
        usb_reply(fd, "OK rebooting\n");
        sync();
        syscall(SYS_reboot, 0xfee1dead, 672274793, 0x01234567, 0);
    } else if (length == 6 && !memcmp(line, "status", length)) {
        char reply[96];
        snprintf(reply, sizeof(reply), "OK mongodroid wifi=%d connection=%d storage=%d\n",
                 atomic_load(&wifi_status), atomic_load(&connection_state), settings_dir >= 0);
        usb_reply(fd, reply);
    } else if (length) {
        usb_reply(fd, "ERR unknown command\n");
    }
}

static void usb_session(int fd) {
    struct termios mode;
    if (tcgetattr(fd, &mode) < 0) {
        klog_hex("HELLO_INIT: USB ACM tcgetattr errno = ", errno);
        return;
    }
    cfmakeraw(&mode);
    mode.c_cflag |= CLOCAL | CREAD;
    if (tcsetattr(fd, TCSANOW, &mode) < 0) {
        klog_hex("HELLO_INIT: USB ACM tcsetattr errno = ", errno);
        return;
    }
    klog("HELLO_INIT: USB ACM tty ready\n");

    char line[576];
    size_t length = 0;
    int overflow = 0;
    for (;;) {
        struct pollfd input = {.fd = fd, .events = POLLIN};
        int ready = poll(&input, 1, -1);
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0 || input.revents & (POLLERR | POLLHUP | POLLNVAL)) return;
        if (!(input.revents & POLLIN)) continue;
        char chunk[128];
        ssize_t count = read(fd, chunk, sizeof(chunk));
        if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (count <= 0) return;
        for (ssize_t i = 0; i < count; i++) {
            if (chunk[i] == '\n') {
                if (overflow) usb_reply(fd, "ERR line too long\n");
                else if (length >= 8 && !memcmp(line, "push-ui ", 8)) {
                    size_t end = length;
                    if (line[end - 1] == '\r') end--;
                    size_t size = 0, pos = 8;
                    while (pos < end && line[pos] >= '0' && line[pos] <= '9' &&
                           size <= UI_UPLOAD_LIMIT)
                        size = size * 10 + (unsigned int)(line[pos++] - '0');
                    if (!size || size > UI_UPLOAD_LIMIT || pos != end || i + 1 != count)
                        usb_reply(fd, "ERR invalid upload header\n");
                    else if (!usb_upload_ui(fd, size)) return;
                } else if (length >= 9 && !memcmp(line, "push-app ", 9)) {
                    size_t end = length;
                    if (line[end - 1] == '\r') end--;
                    size_t size = 0, pos = 9;
                    while (pos < end && line[pos] >= '0' && line[pos] <= '9' &&
                           size <= APP_PACKAGE_LIMIT)
                        size = size * 10 + (unsigned int)(line[pos++] - '0');
                    if (!size || size > APP_PACKAGE_LIMIT || pos != end || i + 1 != count)
                        usb_reply(fd, "ERR invalid app upload header\n");
                    else {
                        // Receive TAR file to temp location
                        usb_reply(fd, "READY\n");
                        char tmp_path[256] = "/tmp/app-upload.hlapp";
                        FILE *f = fopen(tmp_path, "wb");
                        if (!f) {
                            usb_reply(fd, "ERR cannot create temp file\n");
                        } else {
                            size_t received = 0;
                            char buffer[4096];
                            int ok = 1;
                            while (received < size && ok) {
                                struct pollfd poll_input = {.fd = fd, .events = POLLIN};
                                if (poll(&poll_input, 1, 5000) <= 0) { ok = 0; break; }
                                size_t remaining = size - received;
                                ssize_t n = read(fd, buffer, remaining < sizeof(buffer) ? remaining : sizeof(buffer));
                                if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
                                if (n <= 0) { ok = 0; break; }
                                if (fwrite(buffer, 1, n, f) != (size_t)n) { ok = 0; break; }
                                received += n;
                            }
                            fclose(f);
                            if (!ok || received != size) {
                                remove(tmp_path);
                                usb_reply(fd, "ERR incomplete upload\n");
                            } else {
                                // Install the app
                                if (install_app(tmp_path)) {
                                    usb_reply(fd, "OK app installed\n");
                                } else {
                                    usb_reply(fd, "ERR invalid app package\n");
                                }
                                remove(tmp_path);
                            }
                        }
                    }
                } else usb_command(fd, line, length);
                length = 0;
                overflow = 0;
            } else if (length < sizeof(line)) {
                line[length++] = chunk[i];
            } else {
                overflow = 1;
            }
        }
    }
}

static void usb_create_tty(const char *name, const char *device) {
    char path[96];
    snprintf(path, sizeof(path), "/sys/class/tty/%s/dev", name);
    FILE *file = fopen(path, "r");
    if (!file) return;
    unsigned int major_number, minor_number;
    int found = fscanf(file, "%u:%u", &major_number, &minor_number);
    fclose(file);
    if (found == 2 && mknod(device, S_IFCHR | 0600, makedev(major_number, minor_number)) < 0 &&
        errno != EEXIST)
        klog_hex("HELLO_INIT: USB ACM mknod errno = ", errno);
}

void *usb_start(void *unused) {
    const struct timespec retry = {0, 200000000};
    if (!usb_acm_setup()) {
        klog_hex("HELLO_INIT: USB ACM setup errno = ", errno);
        return NULL;
    }
    int composite = usb_composite_setup();
    int bound = composite && usb_acm_bind();
    if (!bound) {
        unlink(STORAGE_LINK);
        write_str_file(USB_GADGET "/bDeviceClass", "0x02\n");
        write_str_file(USB_GADGET "/bDeviceSubClass", "0\n");
        write_str_file(USB_GADGET "/bDeviceProtocol", "0\n");
        write_str_file(USB_GADGET "/strings/0x409/serialnumber", "\n");
    }
    for (int attempt = 0; !bound && !usb_acm_bind(); attempt++) {
        if (attempt == 49) {
            klog("HELLO_INIT: USB ACM could not bind a UDC\n");
            return NULL;
        }
        nanosleep(&retry, NULL);
    }
    atomic_store(&storage_available, bound);
    klog(bound ? "HELLO_INIT: USB mass storage and ACM bound\n" : "HELLO_INIT: USB ACM only\n");
    storage_boot();
    unsigned int port = 0;
    FILE *port_file = fopen(USB_GADGET "/functions/acm.usb0/port_num", "r");
    if (port_file) {
        if (fscanf(port_file, "%u", &port) != 1) port = 0;
        fclose(port_file);
    }
    char tty[24], device[32];
    snprintf(tty, sizeof(tty), "ttyGS%u", port);
    snprintf(device, sizeof(device), "/dev/%s", tty);
    int last_error = 0;
    for (;;) {
        int fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0 && errno == ENOENT) {
            usb_create_tty(tty, device);
            fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        }
        if (fd >= 0) {
            last_error = 0;
            usb_session(fd);
            close(fd);
        } else if (errno != last_error) {
            last_error = errno;
            klog_hex("HELLO_INIT: USB ACM tty open errno = ", last_error);
        }
        nanosleep(&retry, NULL);
    }
}
