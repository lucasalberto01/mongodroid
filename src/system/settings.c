#include "settings.h"
#include "system/platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

/* Private storage on the A01's existing cache partition. */
int settings_dir = -1;

/* Descobre o número do bloco pelo sysfs, sem fixar major/minor. */
static int block_device(const char *name, const char *device, const char *partname) {
  char path[128];
  snprintf(path, sizeof(path), "/sys/class/block/%s/uevent", name);
  FILE *file = NULL;
  for (int attempt = 0; attempt < 40 && !file; attempt++) {
    file = fopen(path, "r");
    if (!file) sleep_ms50();
  }
  if (!file) return 0;

  char         line[128];
  char         actual[64]   = "";
  unsigned int major_number = 0, minor_number = 0;
  while (fgets(line, sizeof(line), file)) {
    if (sscanf(line, "PARTNAME=%63s", actual) == 1) continue;
    if (sscanf(line, "MAJOR=%u", &major_number) != 1) {
      sscanf(line, "MINOR=%u", &minor_number);
    }
  }
  fclose(file);
  if (strcmp(actual, partname) || !major_number) return 0;

  dev_t number = makedev(major_number, minor_number);
  if (mknod(device, S_IFBLK | 0600, number) < 0 && errno != EEXIST) return 0;
  struct stat info;
  if (lstat(device, &info) < 0 || !S_ISBLK(info.st_mode) || info.st_rdev != number) return 0;
  return 1;
}

/* O espaço antigo do Android (userdata, f2fs) vira /data do Mongodroid. */
void data_mount(void) {
  const char *device     = "/dev/" HELLO_USERDATA_BLOCK;
  const char *mountpoint = "/data";
  if (!block_device(HELLO_USERDATA_BLOCK, device, "userdata")) {
    klog("HELLO_INIT: data partition unavailable\n");
    return;
  }
  if (mkdir(mountpoint, 0700) < 0 && errno != EEXIST) return;
  if (mount(device, mountpoint, "f2fs", MS_NODEV | MS_NOSUID, NULL) < 0 && errno != EBUSY) {
    klog_hex("HELLO_INIT: data mount errno = ", errno);
    return;
  }
  klog("HELLO_INIT: data partition mounted at /data\n");
}

void settings_mount(void) {
  const char *mountpoint = CACHE_MOUNT_PATH;
  const char *device     = "/dev/" HELLO_CACHE_BLOCK;

  if (!block_device(HELLO_CACHE_BLOCK, device, "cache")) {
    klog("HELLO_INIT: cache partition identity unavailable\n");
    return;
  }
  if ((mkdir(mountpoint, 0700) < 0 && errno != EEXIST) || mount(device, mountpoint, "ext4", MS_NODEV | MS_NOSUID | MS_NOEXEC, NULL) < 0) {
    klog_hex("HELLO_INIT: cache mount errno = ", errno);
    return;
  }
  const char *path = SETTINGS_PATH;
  struct stat info;
  if (mkdir(path, 0700) < 0 && errno != EEXIST) {
    klog_hex("HELLO_INIT: settings mkdir errno = ", errno);
    return;
  }
  int fd = open(path, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) {
    klog_hex("HELLO_INIT: settings open errno = ", errno);
    return;
  }
  if (fstat(fd, &info) || info.st_uid != 0 || (info.st_mode & 077)) {
    klog("HELLO_INIT: settings directory is not private to root\n");
    close(fd);
    return;
  }
  settings_dir = fd;
  if ((mkdirat(fd, "home", 0700) < 0 && errno != EEXIST) || fstatat(fd, "home", &info, AT_SYMLINK_NOFOLLOW) < 0 || !S_ISDIR(info.st_mode) || info.st_uid != 0 || (info.st_mode & 077)) {
    klog("HELLO_INIT: persistent home unavailable\n");
    return;
  }
  /* Prefere o /home grande em /data; a cópia no cache permanece
     como reserva se o cartão ainda não tiver o diretório migrado. */
  const char *home = SETTINGS_PATH "/home";
  struct stat data_home;
  if (!stat(DATA_PATH "/home", &data_home) && S_ISDIR(data_home.st_mode)) home = DATA_PATH "/home";
  if ((mkdir("/home", 0700) < 0 && errno != EEXIST) || mount(home, "/home", NULL, MS_BIND, NULL) < 0) klog_hex("HELLO_INIT: home mount errno = ", errno);
}

int settings_read(const char *name, char *buffer, size_t capacity) {
  if (settings_dir < 0) {
    return 0;
  }

  int fd = openat(settings_dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    return 0;
  }
  struct stat info;
  ssize_t     size = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) ? read(fd, buffer, capacity) : -1;
  close(fd);
  if (size <= 0 || (size_t)size >= capacity) {
    return 0;
  }
  buffer[size] = '\0';
  return 1;
}

int settings_write(const char *name, const char *value) {
  if (settings_dir < 0) {
    return 0;
  }
  char temporary[48];
  snprintf(temporary, sizeof(temporary), "%s.new", name);
  unlinkat(settings_dir, temporary, 0);
  int fd = openat(settings_dir, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) {
    return 0;
  }
  size_t size = strlen(value);
  int    ok   = write(fd, value, size) == (ssize_t)size && fsync(fd) == 0;
  if (close(fd) < 0) {
    ok = 0;
  }
  if (ok && renameat(settings_dir, temporary, settings_dir, name) == 0) {
    return fsync(settings_dir) == 0;
  }
  unlinkat(settings_dir, temporary, 0);
  return 0;
}
JSValue js_note_storage(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (!argc) {
    char note[2049];
    return JS_NewString(ctx, settings_read("note.txt", note, sizeof(note)) ? note : "");
  }
  size_t      length;
  const char *note = JS_ToCStringLen(ctx, &length, argv[0]);
  if (!note) return JS_EXCEPTION;
  int saved = length <= 2048 && strlen(note) == length && settings_write("note.txt", note);
  JS_FreeCString(ctx, note);
  return JS_NewBool(ctx, saved);
}
