/* Terminal: shell do Alpine dentro de um PTY.

   O app .hlapp desenha a tela em JavaScript; este módulo cuida do PTY,
   do chroot e da troca de bytes com o shell. Cada worker de app tem o
   próprio processo, então um shell por contexto é suficiente. */
#include "terminal.h"
#include "system/platform.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "system/settings.h"

#define ALPINE_ROOT DATA_PATH "/alpine"
#define ALPINE_HOME DATA_PATH "/home"
#define LEGACY_ALPINE_ROOT "/data/hello/alpine"
#define LEGACY_ALPINE_HOME "/data/hello/home"
#define READ_LIMIT 16384
#define MAX_COLS 160
#define MAX_ROWS 64

static int   master_fd = -1;
static pid_t shell_pid = -1;
static char  active_alpine_root[128], active_alpine_home[128];

/* /proc/mounts é a fonte mais simples para saber se o bind já existe. */
static int mounted(const char *target) {
  FILE *file = fopen("/proc/mounts", "r");
  if (!file) return 0;
  char line[512], device[256], mountpoint[256];
  int  found = 0;
  while (fgets(line, sizeof(line), file)) {
    if (sscanf(line, "%255s %255s", device, mountpoint) == 2 && !strcmp(mountpoint, target)) {
      found = 1;
      break;
    }
  }
  fclose(file);
  return found;
}

static int ensure_mount(const char *source, const char *target) {
  if (mounted(target)) return 1;
  if (mkdir(target, 0755) < 0 && errno != EEXIST) return 0;
  return mount(source, target, NULL, MS_BIND, NULL) == 0;
}

static int select_alpine_paths(void) {
  const struct { const char *root, *home; int legacy; } candidates[] = {
      {ALPINE_ROOT, ALPINE_HOME, 0},
      {LEGACY_ALPINE_ROOT, LEGACY_ALPINE_HOME, 1},
  };
  for (size_t i = 0; i < sizeof(candidates) / sizeof(*candidates); i++) {
    char shell[160];
    struct stat shell_info, home_info;
    snprintf(shell, sizeof(shell), "%s/bin/sh", candidates[i].root);
    if (stat(shell, &shell_info) || !S_ISREG(shell_info.st_mode) ||
        stat(candidates[i].home, &home_info) || !S_ISDIR(home_info.st_mode)) continue;
    snprintf(active_alpine_root, sizeof(active_alpine_root), "%s", candidates[i].root);
    snprintf(active_alpine_home, sizeof(active_alpine_home), "%s", candidates[i].home);
    if (candidates[i].legacy) klog("HELLO_INIT: terminal using legacy Alpine data path\n");
    return 1;
  }
  return 0;
}

/* O chroot precisa de /dev, /proc, /sys e do /home compartilhado. */
static int prepare_root(void) {
  if (!select_alpine_paths()) return 0;
  if (mknod("/dev/ptmx", S_IFCHR | 0600, makedev(5, 2)) < 0 && errno != EEXIST) return 0;
  if ((mkdir("/dev/pts", 0755) < 0 && errno != EEXIST) ||
      (!mounted("/dev/pts") && mount("devpts", "/dev/pts", "devpts", 0, NULL) < 0 && errno != EBUSY))
    return 0;
  char target[192];
  snprintf(target, sizeof(target), "%s/dev", active_alpine_root);
  if (!ensure_mount("/dev", target)) return 0;
  snprintf(target, sizeof(target), "%s/proc", active_alpine_root);
  if (!ensure_mount("/proc", target)) return 0;
  snprintf(target, sizeof(target), "%s/sys", active_alpine_root);
  if (!ensure_mount("/sys", target)) return 0;
  snprintf(target, sizeof(target), "%s/home", active_alpine_root);
  if (!ensure_mount(active_alpine_home, target)) return 0;
  return 1;
}

static JSValue js_term_start(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int32_t cols = 80, rows = 24;
  if (argc >= 1 && JS_ToInt32(ctx, &cols, argv[0])) return JS_EXCEPTION;
  if (argc >= 2 && JS_ToInt32(ctx, &rows, argv[1])) return JS_EXCEPTION;
  if (master_fd >= 0) return JS_TRUE;
  if (cols < 20 || cols > MAX_COLS || rows < 4 || rows > MAX_ROWS) return JS_FALSE;
  if (!prepare_root()) {
    klog("HELLO_INIT: terminal root unavailable\n");
    return JS_FALSE;
  }

  int master = posix_openpt(O_RDWR | O_NOCTTY);
  if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0) {
    if (master >= 0) close(master);
    return JS_FALSE;
  }
  const char *name = ptsname(master);
  int         slave = name ? open(name, O_RDWR | O_NOCTTY) : -1;
  if (slave < 0) {
    close(master);
    return JS_FALSE;
  }

  /* O shell recebe o tamanho antes do exec para o prompt já nascer certo. */
  struct winsize size = {.ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols};
  ioctl(master, TIOCSWINSZ, &size);

  pid_t child = fork();
  if (child < 0) {
    close(slave);
    close(master);
    return JS_FALSE;
  }
  if (child == 0) {
    /* Sem os descritores da UI: o shell só fala pelo PTY. */
    for (int fd = 3; fd < 64; fd++)
      if (fd != slave) close(fd);
    setsid();
    ioctl(slave, TIOCSCTTY, 0);
    dup2(slave, STDIN_FILENO);
    dup2(slave, STDOUT_FILENO);
    dup2(slave, STDERR_FILENO);
    if (slave > STDERR_FILENO) close(slave);
    /* Se o app fechar, o shell não fica órfão rodando em segundo plano. */
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (chroot(active_alpine_root) < 0) _exit(127);
    if (chdir("/home") < 0) chdir("/");
    char *env[] = {"PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin",
                    "HOME=/home", "TERM=xterm-256color", "LANG=C", "PS1=\\w \\$ ", NULL};
    char *args[] = {"/bin/sh", "-l", NULL};
    execve(args[0], args, env);
    _exit(127);
  }

  close(slave);
  fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);
  master_fd = master;
  shell_pid = child;
  return JS_TRUE;
}

static JSValue js_term_read(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (master_fd < 0) return JS_NewStringLen(ctx, "", 0);
  char buffer[READ_LIMIT];
  size_t length = 0;
  /* Lê o que estiver disponível sem bloquear o loop da interface. */
  for (int attempt = 0; attempt < 8 && length < sizeof(buffer); attempt++) {
    ssize_t count = read(master_fd, buffer + length, sizeof(buffer) - length);
    if (count > 0) {
      length += (size_t)count;
      continue;
    }
    if (count < 0 && errno == EINTR) continue;
    break;
  }
  return JS_NewStringLen(ctx, buffer, length);
}

static JSValue js_term_write(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (master_fd < 0 || argc != 1) return JS_FALSE;
  size_t      length;
  const char *data = JS_ToCStringLen(ctx, &length, argv[0]);
  if (!data) return JS_EXCEPTION;
  size_t written = 0;
  while (written < length) {
    ssize_t count = write(master_fd, data + written, length - written);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) break;
    written += (size_t)count;
  }
  JS_FreeCString(ctx, data);
  return JS_NewBool(ctx, written == length);
}

static JSValue js_term_resize(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int32_t cols, rows;
  if (master_fd < 0 || argc != 2 || JS_ToInt32(ctx, &cols, argv[0]) || JS_ToInt32(ctx, &rows, argv[1])) return JS_FALSE;
  if (cols < 20 || cols > MAX_COLS || rows < 4 || rows > MAX_ROWS) return JS_FALSE;
  struct winsize size = {.ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols};
  return JS_NewBool(ctx, ioctl(master_fd, TIOCSWINSZ, &size) == 0);
}

static JSValue js_term_alive(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (shell_pid <= 0) return JS_FALSE;
  int status;
  if (waitpid(shell_pid, &status, WNOHANG) == shell_pid) {
    shell_pid = -1;
    if (master_fd >= 0) close(master_fd);
    master_fd = -1;
    return JS_FALSE;
  }
  return JS_TRUE;
}

static JSValue js_term_stop(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (shell_pid > 0) {
    kill(shell_pid, SIGHUP);
    while (waitpid(shell_pid, NULL, 0) < 0 && errno == EINTR) {}
    shell_pid = -1;
  }
  if (master_fd >= 0) {
    close(master_fd);
    master_fd = -1;
  }
  return JS_UNDEFINED;
}

static const JSCFunctionListEntry terminal_exports[] = {
  JS_CFUNC_DEF("start", 2, js_term_start),
  JS_CFUNC_DEF("read", 0, js_term_read),
  JS_CFUNC_DEF("write", 1, js_term_write),
  JS_CFUNC_DEF("resize", 2, js_term_resize),
  JS_CFUNC_DEF("alive", 0, js_term_alive),
  JS_CFUNC_DEF("stop", 0, js_term_stop),
};

static int terminal_init(JSContext *ctx, JSModuleDef *module) {
  return JS_SetModuleExportList(ctx, module, terminal_exports, sizeof(terminal_exports) / sizeof(*terminal_exports));
}

JSModuleDef *load_terminal_module(JSContext *ctx, const char *name) {
  JSModuleDef *module = JS_NewCModule(ctx, name, terminal_init);
  if (!module || JS_AddModuleExportList(ctx, module, terminal_exports, sizeof(terminal_exports) / sizeof(*terminal_exports)) < 0) return NULL;
  return module;
}
