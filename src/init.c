/* Mongodroid: init ARM32 com musl estática. */

#include "graphics/framebuffer.h"
#include "graphics/images.h"
#include "network/wifi.h"
#include "runtime/apps.h"
#include "system/cpu.h"
#include "system/settings.h"
#include "ui/controller.h"
#include "usb/serial.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

/* ABI evdev ARM32: timeval de dois longs seguido de type, code e value. */
static void setup_environment(void) {
  /* 1) kmsg (pode falhar se /dev nao montado; segue) */
  g_kmsg = (int)open("/dev/kmsg", O_WRONLY, 0);

  klog("HELLO_INIT: Mongodroid on " HELLO_DEVICE_NAME "\r\n");
  klog("HELLO_INIT: init ARM32 linked statically with musl.\r\n");

  /* 2) Monta pseudo-filesystems (best effort) */
  mount("proc", "/proc", "proc", 0, 0);
  mount("sysfs", "/sys", "sysfs", 0, 0);
  mount("devtmpfs", "/dev", "devtmpfs", 0, 0);
  /* Este init é o único userspace; preserva o diagnóstico do primeiro boot. */
  write_str_file("/proc/sys/kernel/printk_devkmsg", "on\n");

  /* Nenhum ueventd está rodando. Recusa o firmware externo desta tela para o driver poder seguir com a cópia interna, como no TWRP. */
  const char *firmware_loading = "/sys/class/firmware/focaltech_ts_fw_helitai_mdt.bin/loading";
  int         firmware         = open(firmware_loading, O_WRONLY, 0);

  if (firmware >= 0) {
    long result = write(firmware, "-1\n", 3);
    close(firmware);
    klog_hex("HELLO_INIT: external touch firmware decline = ", result);
  }

  /* Reabre kmsg caso devtmpfs tenha acabado de montar */
  if (g_kmsg < 0) {
    g_kmsg = (int)open("/dev/kmsg", O_WRONLY, 0);
  }
}

static void hello_main(void) {
  setup_environment();
  data_mount();
  settings_mount();
  apps_init();
  cpu_init();

  klog(settings_dir >= 0 ? "HELLO_INIT: settings storage ready\n" : "HELLO_INIT: settings storage unavailable\n");

  // Start USB ACM worker thread
  pthread_t usb;
  if (pthread_create(&usb, NULL, usb_start, NULL) == 0) {
    pthread_detach(usb);
  } else {
    klog("HELLO_INIT: could not start USB ACM worker\n");
  }

  framebuffer_test_quickjs();

  pthread_t wifi;
  if (pthread_create(&wifi, NULL, wifi_start, NULL) == 0) {
    pthread_detach(wifi);
  } else {
    atomic_store(&wifi_status, -1);
  }

  static struct framebuffer display;
  setup_framebuffer(&display);

  long touch_mode = ioctl(display.fd, FBIOGET_VSCREENINFO, &display.mode);
  klog_hex("HELLO_INIT: touch framebuffer query = ", touch_mode);
  if (touch_mode == 0) {
    ui_run(display.fd, &display.mode, display.pixels, display.stride, display.bytes);
  }
  sleep_forever();
}

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--app-worker") && getpid() != 1) return app_worker_main();
  if (argc == 3 && !strcmp(argv[1], "--decode-image") && getpid() != 1) return image_decode_main(argv[2]);
  hello_main();
  sleep_forever();
  return 0;
}
