#include "power.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Read-only telemetry from the kernel; absent attributes are omitted. */

static int power_read(const char *path, char *value, size_t size) {
  FILE *file = fopen(path, "r");
  if (!file) {
    return 0;
  }
  int ok = fgets(value, size, file) != NULL;
  fclose(file);
  if (!ok) {
    return 0;
  }
  value[strcspn(value, "\r\n")] = '\0';
  return value[0] != '\0';
}

void power_property(JSContext *ctx, JSValue object, const char *key, const char *path, int numeric) {
  char value[160];

  if (!power_read(path, value, sizeof(value))) {
    return;
  }

  if (!numeric) {
    JS_SetPropertyStr(ctx, object, key, JS_NewString(ctx, value));
    return;
  }
  char *end;
  errno       = 0;
  long number = strtol(value, &end, 10);

  if (!errno && end != value && !*end) {
    JS_SetPropertyStr(ctx, object, key, JS_NewInt64(ctx, number));
  }
}

JSValue js_power_details(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  static const struct {
    const char *key, *file;
    int         numeric;
  } battery_fields[] = {
    {"health", "health", 0},
    {"technology", "technology", 0},
    {"voltage", "voltage_now", 1},
    {"current", "current_now", 1},
    {"averageCurrent", "current_avg", 1},
    {"power", "power_now", 1},
    {"charge", "charge_now", 1},
    {"full", "charge_full", 1},
    {"design", "charge_full_design", 1},
    {"cycles", "cycle_count", 1},
    {"energy", "energy_now", 1},
    {"energyFull", "energy_full", 1},
    {"energyDesign", "energy_full_design", 1},
  };

  // Cria um objeto JavaScript para armazenar os detalhes da energia do sistema.
  JSValue result = JS_NewObject(ctx);
  if (JS_IsException(result)) {
    return result;
  }

  for (size_t i = 0; i < sizeof(battery_fields) / sizeof(*battery_fields); i++) {
    char path[128];
    snprintf(path, sizeof(path), BATTERY_SYSFS "%s", battery_fields[i].file);
    power_property(ctx, result, battery_fields[i].key, path, battery_fields[i].numeric);
  }

  power_property(ctx, result, "sleepStates", "/sys/power/state", 0);
  power_property(ctx, result, "memorySleep", "/sys/power/mem_sleep", 0);
  power_property(ctx, result, "wakeIrq", "/sys/power/pm_wakeup_irq", 0);

  JSValue sources = JS_NewArray(ctx);
  DIR    *dir     = opendir("/sys/class/power_supply");
  if (dir) {
    struct dirent *entry;
    unsigned int   count = 0;
    while (count < 8 && (entry = readdir(dir))) {
      if (entry->d_name[0] == '.') {
        continue;
      }
      char path[384], online[16];
      snprintf(path, sizeof(path), "/sys/class/power_supply/%s/online", entry->d_name);
      if (!power_read(path, online, sizeof(online)) || (strcmp(online, "1") && strcmp(online, "0"))) {
        continue;
      }
      JSValue source = JS_NewObject(ctx);
      JS_SetPropertyStr(ctx, source, "name", JS_NewString(ctx, entry->d_name));
      JS_SetPropertyStr(ctx, source, "online", JS_NewBool(ctx, online[0] == '1'));
      snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", entry->d_name);
      power_property(ctx, source, "type", path, 0);
      snprintf(path, sizeof(path), "/sys/class/power_supply/%s/current_max", entry->d_name);
      power_property(ctx, source, "currentMax", path, 1);
      JS_SetPropertyUint32(ctx, sources, count++, source);
    }
    closedir(dir);
  }
  JS_SetPropertyStr(ctx, result, "sources", sources);
  return result;
}
