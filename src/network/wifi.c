#include "wifi.h"
#include "system/date-time.h"
#include "system/platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Inicialização do rádio stock. O carregador do kernel 4.9 pode pedir
   os arquivos via sysfs, normalmente atendido pelo ueventd do Android. */
#include <arpa/inet.h>
#include <net/if.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <sys/wait.h>

#include "common.h"
#include "crypto/sha1.h"
#include "system/settings.h"

atomic_int connection_state;
#define WPA_CONFIG "/tmp/hello-wpa.conf"
#define WPA_SAVED "wifi.conf"
static atomic_int wifi_save_failed;

static int wpa_request(const char *command, char *reply, size_t capacity) {
  struct sockaddr_un local  = {.sun_family = AF_UNIX};
  struct sockaddr_un remote = {.sun_family = AF_UNIX, .sun_path = "/tmp/a01-wpa/wlan0"};
  snprintf(local.sun_path + 1, sizeof(local.sun_path) - 1, "hello-wpa-%ld", (long)getpid());
  int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return 0;

  ssize_t count = -1;
  if (bind(fd, (struct sockaddr *)&local, sizeof(local)) == 0 && connect(fd, (struct sockaddr *)&remote, sizeof(remote)) == 0 && send(fd, command, strlen(command), 0) >= 0) {
    struct pollfd wait = {.fd = fd, .events = POLLIN};
    if (poll(&wait, 1, 100) > 0) {
      count = recv(fd, reply, capacity - 1, 0);
    }
  }
  close(fd);

  if (count <= 0) return 0;
  reply[count] = '\0';
  return 1;
}

static int wifi_session_control(int forget) {
  char reply[64];
  if (atomic_load(&connection_state) < 2) return 0;
  if (!wpa_request(forget ? "TERMINATE" : "DISCONNECT", reply, sizeof(reply)) || strncmp(reply, "OK", 2)) return 0;
  FILE *lease = fopen("/tmp/a01-dhcp.pid", "r");
  if (lease) {
    int pid;
    if (fscanf(lease, "%d", &pid) == 1 && pid > 1) kill(pid, SIGTERM);
    fclose(lease);
  }
  char *argv[] = {"/wifi/dhcp.sh", "deconfig", NULL};
  char *env[]  = {"PATH=/bin", "interface=wlan0", NULL};
  pid_t child;
  if (posix_spawn(&child, argv[0], NULL, NULL, argv, env) == 0)
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
    }
  atomic_store(&connection_state, forget ? 0 : 3);
  return 1;
}

static void *wifi_connect_worker(void *saved_config) {
  pid_t pid;
  char *argv[] = {"/wifi/connect", WPA_CONFIG, NULL};
  char *env[]  = {"PATH=/bin", NULL};
  int   ok     = 0;
  if (posix_spawn(&pid, argv[0], NULL, NULL, argv, env) == 0) {
    int   status;
    pid_t result;
    do {
      result = waitpid(pid, &status, 0);
    } while (result < 0 && errno == EINTR);
    ok = result == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
  }
  if (ok && saved_config) {
    atomic_store(&wifi_save_failed, !settings_write(WPA_SAVED, saved_config));
  }
  free(saved_config);
  unlink(WPA_CONFIG);
  atomic_store(&connection_state, ok ? 2 : -1);
  if (ok) start_clock_sync();
  klog(ok ? "HELLO_INIT: Wi-Fi DHCP complete\n" : "HELLO_INIT: Wi-Fi connection failed\n");
  return NULL;
}

static int start_wpa(const char *config, int remember) {
  if (atomic_load(&connection_state) == 3 && !wifi_session_control(1)) return 0;
  if (atomic_load(&connection_state) > 0) return 0;
  char *saved = remember ? strdup(config) : NULL;
  if (remember && !saved) return 0;
  int fd = open(WPA_CONFIG, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) {
    free(saved);
    return 0;
  }
  size_t    size    = strlen(config);
  ssize_t   written = write(fd, config, size);
  int       closed  = close(fd);
  pthread_t worker;
  atomic_store(&wifi_save_failed, 0);
  atomic_store(&connection_state, 1);
  if (written != (ssize_t)size || closed < 0 || pthread_create(&worker, NULL, wifi_connect_worker, saved) != 0) {
    free(saved);
    unlink(WPA_CONFIG);
    atomic_store(&connection_state, -1);
    return 0;
  }
  pthread_detach(worker);
  return 1;
}

static int connect_wpa(const char *ssid, size_t ssid_len, const char *password, size_t length) {
  if (!ssid_len || ssid_len > 32 || length < 8 || length > 63 || (atomic_load(&connection_state) > 0 && atomic_load(&connection_state) != 3)) return 0;
  for (size_t i = 0; i < length; i++)
    if (password[i] < 32 || password[i] > 126 || password[i] == '"' || password[i] == '\\') return 0;

  unsigned char key[32];
  if (pbkdf2_sha1(password, (const unsigned char *)ssid, ssid_len, 4096, key, sizeof(key))) return 0;
  char hex_ssid[65], hex_key[65], config[256];
  for (size_t i = 0; i < ssid_len; i++) snprintf(hex_ssid + i * 2, 3, "%02x", (unsigned char)ssid[i]);
  for (size_t i = 0; i < sizeof(key); i++) snprintf(hex_key + i * 2, 3, "%02x", key[i]);
  snprintf(config,
           sizeof(config),
           "ctrl_interface=/tmp/a01-wpa\nnetwork={\nssid=%s\n"
           "key_mgmt=WPA-PSK\nproto=RSN\npsk=%s\n}\n",
           hex_ssid,
           hex_key);
  return start_wpa(config, 1);
}

int wlan_ipv4(char address[INET_ADDRSTRLEN]) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return 0;
  struct ifreq request = {.ifr_name = "wlan0"};
  int          result  = ioctl(fd, SIOCGIFADDR, &request);
  close(fd);
  if (result < 0) return 0;
  struct sockaddr_in ip;
  memcpy(&ip, &request.ifr_addr, sizeof(ip));
  return ip.sin_addr.s_addr && inet_ntop(AF_INET, &ip.sin_addr, address, INET_ADDRSTRLEN);
}

static atomic_int wifi_loading = 1;
atomic_int wifi_status; /* 0: inicializando, 1: pronto, -1: falhou */

static void serve_wifi_firmware(const char *device, const char *request, const char *name) {
  char path[256], loading[256];
  snprintf(path, sizeof(path), "/wifi/%s", name);
  int source = open(path, O_RDONLY);
  if (source < 0) return;
  snprintf(loading, sizeof(loading), "/sys/devices/platform/soc/%s/firmware/%s/loading", device, request);
  if (write_str_file(loading, "1\n")) {
    snprintf(path, sizeof(path), "/sys/devices/platform/soc/%s/firmware/%s/data", device, request);
    int     target = open(path, O_WRONLY);
    int     ok     = target >= 0;
    char    buffer[4096];
    ssize_t count;
    while (ok && (count = read(source, buffer, sizeof(buffer))) != 0) {
      if (count < 0 && errno == EINTR) continue;
      ok = count > 0 && write(target, buffer, count) == count;
    }
    if (target >= 0) close(target);
    write_str_file(loading, ok ? "0\n" : "-1\n");
  }
  close(source);
}

static void *wifi_firmware_loop(void *unused) {
  static const char *const segments[] = {
    "wcnss.mdt",
    "wcnss.b00",
    "wcnss.b01",
    "wcnss.b02",
    "wcnss.b04",
    "wcnss.b06",
    "wcnss.b09",
    "wcnss.b10",
    "wcnss.b11",
    "wcnss.b12",
  };
  static const char *const files[] = {
    "WCNSS_qcom_wlan_nv.bin",
    "WCNSS_cfg.dat",
    "WCNSS_qcom_cfg.ini",
  };
  static const char pronto[] = "a21b000.qcom,pronto";
  static const char wlan[]   = "a000000.qcom,wcnss-wlan";
  while (atomic_load(&wifi_loading)) {
    for (size_t i = 0; i < sizeof(segments) / sizeof(*segments); i++) serve_wifi_firmware(pronto, segments[i], segments[i]);
    for (size_t i = 0; i < sizeof(files) / sizeof(*files); i++) {
      char request[96];
      snprintf(request, sizeof(request), "wlan!prima!%s", files[i]);
      serve_wifi_firmware(pronto, request, files[i]);
      serve_wifi_firmware(wlan, request, files[i]);
    }
    sleep_ms50();
  }
  return NULL;
}

static int open_wcnss(void) {
  int fd = open("/dev/wcnss_wlan", O_RDONLY);
  if (fd >= 0 || errno != ENOENT) return fd;
  FILE *device = fopen("/sys/class/wcnss/wcnss_wlan/dev", "r");
  if (!device) return -1;
  unsigned int major_number, minor_number;
  int          count = fscanf(device, "%u:%u", &major_number, &minor_number);
  fclose(device);
  if (count != 2 || mknod("/dev/wcnss_wlan", S_IFCHR | 0600, makedev(major_number, minor_number)) < 0) return -1;
  return open("/dev/wcnss_wlan", O_RDONLY);
}

static int set_wlan_enabled(int enabled) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return -1;
  struct ifreq request = {.ifr_name = "wlan0"};
  int          result  = ioctl(fd, SIOCGIFFLAGS, &request);
  if (result == 0) {
    if (enabled)
      request.ifr_flags |= IFF_UP;
    else
      request.ifr_flags &= ~IFF_UP;
    result = ioctl(fd, SIOCSIFFLAGS, &request);
  }
  close(fd);
  return result;
}

static int bring_wlan_up(void) {
  return set_wlan_enabled(1);
}

void *wifi_start(void *unused) {
  pthread_t loader;
  int       ready = 0;
  if (pthread_create(&loader, NULL, wifi_firmware_loop, NULL) == 0) {
    int wcnss = open_wcnss();
    if (wcnss >= 0) {
      int module = open("/wifi/pronto_wlan.ko", O_RDONLY);
      if (module >= 0) {
        if (syscall(SYS_finit_module, module, "", 0) == 0)
          ready = bring_wlan_up() == 0;
        else
          klog_hex("HELLO_INIT: pronto_wlan errno = ", errno);
        close(module);
      }
      close(wcnss);
    } else {
      klog_hex("HELLO_INIT: wcnss open errno = ", errno);
    }
    atomic_store(&wifi_loading, 0);
    pthread_join(loader, NULL);
  }
  char saved[256];
  if (ready && settings_read(WPA_SAVED, saved, sizeof(saved))) start_wpa(saved, 0);
  atomic_store(&wifi_status, ready ? 1 : -1);
  klog(ready ? "HELLO_INIT: wlan0 up\n" : "HELLO_INIT: Wi-Fi initialization failed\n");
  return NULL;
}

/* Wireless Extensions ABI for the ARM32 userspace of this image. */
#define WIFI_SCAN_START 0x8b18
#define WIFI_SCAN_RESULTS 0x8b19
#define WIFI_SCAN_ESSID 0x8b1b
#define WIFI_SCAN_AP 0x8b15
#define WIFI_NETWORK_LIMIT 48

struct wifi_scan_request {
  char interface[IFNAMSIZ];
  union {
    struct {
      void    *data;
      uint16_t length, flags;
    } point;
    char padding[16];
  } value;
};

static pthread_mutex_t scan_lock = PTHREAD_MUTEX_INITIALIZER;
static int             scan_state, scan_error;
static size_t          scan_count;
static char            scan_names[WIFI_NETWORK_LIMIT][33];

static uint16_t scan_word(const unsigned char *data) {
  return data[0] | ((uint16_t)data[1] << 8);
}

static void scan_parse(const unsigned char *data, size_t size) {
  int in_cell = 0;
  for (size_t offset = 0; offset + 4 <= size;) {
    const unsigned char *event   = data + offset;
    size_t               length  = scan_word(event);
    unsigned int         command = scan_word(event + 2);
    if (length < 4 || length > size - offset) break;
    if (command == WIFI_SCAN_AP) in_cell = 1;
    if (in_cell && command == WIFI_SCAN_ESSID && length >= 8) {
      size_t count = scan_word(event + 4);
      if (count && count <= 32 && count <= length - 8 && event[8]) {
        char name[33];
        memcpy(name, event + 8, count);
        name[count]  = '\0';
        size_t index = 0;
        while (index < scan_count && strcmp(scan_names[index], name)) index++;
        if (index == scan_count && scan_count < WIFI_NETWORK_LIMIT) strcpy(scan_names[scan_count++], name);
      }
      in_cell = 0;
    }
    offset += length;
  }
}

static void *wifi_scan_worker(void *unused) {
  unsigned char            buffer[32768];
  struct wifi_scan_request request = {.interface = "wlan0"};
  int                      fd      = socket(AF_INET, SOCK_DGRAM, 0);
  int                      error   = fd < 0 ? errno : 0;
  if (!error) {
    for (int attempt = 0; attempt < 4; attempt++) {
      if (ioctl(fd, WIFI_SCAN_START, &request) == 0 || errno == EBUSY) {
        error = 0;
        break;
      }
      error = errno;
      if (error != EINVAL && error != EAGAIN && error != ENETDOWN) break;
      if (error == ENETDOWN) bring_wlan_up();
      const struct timespec delay = {0, 500000000};
      nanosleep(&delay, NULL);
    }
    if (error) klog_hex("HELLO_INIT: SIOCSIWSCAN errno = ", error);
  }
  size_t length = 0;
  if (!error) {
    error = ETIMEDOUT;
    for (int attempt = 0; attempt < 40; attempt++) {
      const struct timespec wait = {0, 250000000};
      nanosleep(&wait, NULL);
      request.value.point.data   = buffer;
      request.value.point.length = sizeof(buffer);
      request.value.point.flags  = 0;
      if (ioctl(fd, WIFI_SCAN_RESULTS, &request) == 0) {
        length = request.value.point.length;
        error  = length <= sizeof(buffer) ? 0 : EOVERFLOW;
        break;
      }
      if (errno != EAGAIN && errno != EBUSY && errno != EINVAL) {
        error = errno;
        break;
      }
      if (attempt == 39) error = errno;
    }
    if (error) klog_hex("HELLO_INIT: SIOCGIWSCAN errno = ", error);
  }
  if (fd >= 0) close(fd);
  pthread_mutex_lock(&scan_lock);
  scan_count = 0;
  if (!error) scan_parse(buffer, length);
  scan_error = error;
  scan_state = error ? -1 : 2;
  pthread_mutex_unlock(&scan_lock);
  if (error) klog_hex("HELLO_INIT: Wi-Fi scan errno = ", error);
  return NULL;
}

JSValue js_wifi_status(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  return JS_NewInt32(ctx, atomic_load(&wifi_status));
}

JSValue js_wifi_scan(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (atomic_load(&wifi_status) != 1) return JS_FALSE;
  if (atomic_load(&connection_state) == 1) return JS_FALSE;
  pthread_mutex_lock(&scan_lock);
  if (scan_state != 1) {
    pthread_t worker;
    scan_error = pthread_create(&worker, NULL, wifi_scan_worker, NULL);
    scan_state = scan_error ? -1 : 1;
    if (!scan_error) pthread_detach(worker);
  }
  pthread_mutex_unlock(&scan_lock);
  return JS_TRUE;
}

JSValue js_wifi_results(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  pthread_mutex_lock(&scan_lock);
  JSValue result = JS_NULL;
  if (scan_state == -1) result = JS_NewInt32(ctx, scan_error);
  if (scan_state == 2) {
    result = JS_NewArray(ctx);
    for (size_t i = 0; i < scan_count; i++) JS_SetPropertyUint32(ctx, result, i, JS_NewString(ctx, scan_names[i]));
  }
  pthread_mutex_unlock(&scan_lock);
  return result;
}

JSValue js_wifi_connect(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc < 2 || atomic_load(&wifi_status) != 1) return JS_FALSE;
  size_t      ssid_len, password_len;
  const char *ssid = JS_ToCStringLen(ctx, &ssid_len, argv[0]);
  if (!ssid) return JS_EXCEPTION;
  const char *password = JS_ToCStringLen(ctx, &password_len, argv[1]);
  int         ok       = password && connect_wpa(ssid, ssid_len, password, password_len);
  JS_FreeCString(ctx, ssid);
  if (!password) return JS_EXCEPTION;
  JS_FreeCString(ctx, password);
  return JS_NewBool(ctx, ok);
}

JSValue js_wifi_connection(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int  state = atomic_load(&connection_state);
  char address[INET_ADDRSTRLEN];
  if (state == 2 && wlan_ipv4(address)) return JS_NewString(ctx, address);
  return JS_NewInt32(ctx, state);
}

JSValue js_wifi_control(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc != 1) return JS_FALSE;
  int32_t action;
  if (JS_ToInt32(ctx, &action, argv[0])) return JS_EXCEPTION;
  if (action == 0) return JS_NewBool(ctx, wifi_session_control(0));
  if (action == 1) {
    int state = atomic_load(&connection_state);
    if (state == 1 || (state >= 2 && !wifi_session_control(1))) return JS_FALSE;
    if (settings_dir < 0) return JS_NewBool(ctx, state >= 2);
    if (unlinkat(settings_dir, WPA_SAVED, 0) < 0) return JS_NewBool(ctx, errno == ENOENT && state >= 2);
    return JS_NewBool(ctx, fsync(settings_dir) == 0);
  }
  int state = atomic_load(&wifi_status);
  pthread_mutex_lock(&scan_lock);
  int busy = scan_state == 1 || atomic_load(&connection_state) == 1;
  pthread_mutex_unlock(&scan_lock);
  if (busy || (state != 1 && state != 2)) return JS_FALSE;
  if (state == 1 && atomic_load(&connection_state) >= 2 && !wifi_session_control(1)) return JS_FALSE;
  if (set_wlan_enabled(state == 2) < 0) return JS_FALSE;
  atomic_store(&wifi_status, state == 2 ? 1 : 2);
  return JS_TRUE;
}

JSValue js_wifi_details(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  JSValue details = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, details, "saveFailed", JS_NewBool(ctx, atomic_load(&wifi_save_failed)));
  char reply[2048], address[INET_ADDRSTRLEN];
  if (atomic_load(&connection_state) >= 2 && wpa_request("STATUS", reply, sizeof(reply))) {
    char *save;
    for (char *line = strtok_r(reply, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
      char *value = strchr(line, '=');
      if (!value) continue;
      *value++ = '\0';
      if (!strcmp(line, "wpa_state") || !strcmp(line, "ssid") || !strcmp(line, "bssid") || !strcmp(line, "freq") || !strcmp(line, "key_mgmt") || !strcmp(line, "address"))
        JS_SetPropertyStr(ctx, details, line, JS_NewString(ctx, value));
    }
    if (wlan_ipv4(address)) JS_SetPropertyStr(ctx, details, "ip", JS_NewString(ctx, address));

    FILE *file = fopen("/proc/net/route", "r");
    if (file) {
      char          line[256], device[16];
      unsigned long dest, gateway;
      while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, "%15s %lx %lx", device, &dest, &gateway) == 3 && !strcmp(device, "wlan0") && !dest && gateway) {
          struct in_addr ip = {.s_addr = gateway};
          if (inet_ntop(AF_INET, &ip, address, sizeof(address))) JS_SetPropertyStr(ctx, details, "gateway", JS_NewString(ctx, address));
          break;
        }
      }
      fclose(file);
    }
    file = fopen("/etc/resolv.conf", "r");
    if (file) {
      char line[128], server[INET_ADDRSTRLEN];
      int  index = 0;
      while (index < 2 && fgets(line, sizeof(line), file)) {
        if (sscanf(line, "nameserver %15s", server) != 1) continue;
        JS_SetPropertyStr(ctx, details, index++ ? "dns2" : "dns1", JS_NewString(ctx, server));
      }
      fclose(file);
    }
    file = fopen("/proc/net/wireless", "r");
    if (file) {
      char line[256];
      int  signal;
      while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, " wlan0: %*x %*f %d", &signal) != 1) continue;
        JS_SetPropertyStr(ctx, details, "signal", JS_NewInt32(ctx, signal));
        break;
      }
      fclose(file);
    }
  }
  int state = atomic_load(&connection_state);
  JS_SetPropertyStr(ctx, details, "state", JS_NewInt32(ctx, state));
  return details;
}
