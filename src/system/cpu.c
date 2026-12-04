#include "cpu.h"
#include "platform.h"
#include "settings.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *const cpu_governors[] = {NULL, "schedutil", "performance", "powersave"};
static int               cpu_profile;

static int configure_cpu_governors(const char *governor, int save) {
  const char *root      = "/sys/devices/system/cpu/cpufreq";
  DIR        *directory = opendir(root);
  if (!directory) {
    klog_hex("HELLO_INIT: CPU policy directory errno = ", errno);
    return 0;
  }
  struct {
    char path[128], previous[32];
  } policies[32];
  size_t         count = 0;
  int            ok    = 1;
  struct dirent *entry;
  while ((entry = readdir(directory))) {
    unsigned int policy;
    char         extra;
    if (sscanf(entry->d_name, "policy%u%c", &policy, &extra) != 1) continue;
    if (count == sizeof(policies) / sizeof(policies[0])) {
      ok = 0;
      break;
    }
    snprintf(policies[count].path, sizeof(policies[count].path), "%s/policy%u/scaling_governor", root, policy);
    FILE *file = fopen(policies[count].path, "r");
    ok         = file && fscanf(file, "%31s", policies[count].previous) == 1;
    if (file) fclose(file);
    if (!ok) break;
    count++;
  }
  closedir(directory);
  if (!ok || !count) return 0;
  for (size_t i = 0; i < count; i++) {
    if (!strcmp(policies[i].previous, governor)) continue;
    if (!write_str_file(policies[i].path, governor)) {
      for (size_t j = 0; j < i; j++) {
        if (strcmp(policies[j].previous, governor) && !write_str_file(policies[j].path, policies[j].previous)) klog("HELLO_INIT: CPU governor rollback failed\n");
      }
      return 0;
    }
  }
  return save && !settings_write("cpu-governor", governor) ? 2 : 1;
}

JSValue js_cpu_profile(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (!argc) return JS_NewInt32(ctx, cpu_profile);
  int32_t selection;
  if (JS_ToInt32(ctx, &selection, argv[0])) return JS_EXCEPTION;
  if (selection < 1 || (size_t)selection >= sizeof(cpu_governors) / sizeof(cpu_governors[0])) return JS_NewInt32(ctx, 0);
  int result = configure_cpu_governors(cpu_governors[selection], 1);
  if (result) cpu_profile = selection;
  return JS_NewInt32(ctx, result);
}

// Apps API wrappers
void cpu_init(void) {
  char governor[32];
  int  selection = 1;

  if (settings_read("cpu-governor", governor, sizeof(governor))) {
    for (size_t i = 1; i < sizeof(cpu_governors) / sizeof(cpu_governors[0]); i++) {
      if (!strcmp(governor, cpu_governors[i])) {
        selection = i;
      }
    }
  }

  if (configure_cpu_governors(cpu_governors[selection], 0)) {
    cpu_profile = selection;
  } else {
    klog("HELLO_INIT: CPU governor selection failed\n");
  }
}
