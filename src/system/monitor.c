#include "monitor.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void monitor_number(JSContext *ctx, JSValue object, const char *key, double value) {
    JS_SetPropertyStr(ctx, object, key, JS_NewFloat64(ctx, value));
}

static int monitor_frequency(unsigned int cpu) {
    char path[96];
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpufreq/scaling_cur_freq", cpu);
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    int khz = 0;
    if (fscanf(file, "%d", &khz) != 1) khz = 0;
    fclose(file);
    return khz > 0 ? khz / 1000 : 0;
}

static void monitor_processes(JSContext *ctx, JSValue snapshot) {
    DIR *proc = opendir("/proc");
    if (!proc) return;
    JSValue list = JS_NewArray(ctx);
    struct dirent *entry;
    unsigned int index = 0;
    long page_size = sysconf(_SC_PAGESIZE);
    while ((entry = readdir(proc))) {
        char *end;
        long pid = strtol(entry->d_name, &end, 10);
        if (pid <= 0 || *end) continue;
        char path[48], line[4096];
        snprintf(path, sizeof(path), "/proc/%ld/stat", pid);
        FILE *file = fopen(path, "r");
        if (!file) continue;
        size_t length = fread(line, 1, sizeof(line) - 1, file);
        fclose(file);
        line[length] = '\0';
        char *name = strchr(line, '('), *tail = strrchr(line, ')');
        if (!name || !tail || tail <= name || tail[1] != ' ') continue;
        *tail = '\0';
        unsigned long long ticks = 0, start = 0;
        long rss = 0;
        int field = 3;
        char *save;
        for (char *token = strtok_r(tail + 2, " ", &save); token && field <= 24;
             token = strtok_r(NULL, " ", &save), field++) {
            if (field == 14 || field == 15) ticks += strtoull(token, NULL, 10);
            if (field == 22) start = strtoull(token, NULL, 10);
            if (field == 24) rss = strtol(token, NULL, 10);
        }
        if (field <= 24) continue;
        JSValue row = JS_NewObject(ctx);
        monitor_number(ctx, row, "pid", pid);
        monitor_number(ctx, row, "ticks", ticks);
        monitor_number(ctx, row, "start", start);
        if (page_size > 0) monitor_number(ctx, row, "rss", rss > 0 ? (double)rss * page_size / 1024 : 0);
        JS_SetPropertyStr(ctx, row, "name", JS_NewString(ctx, name + 1));
        JS_SetPropertyUint32(ctx, list, index++, row);
    }
    closedir(proc);
    JS_SetPropertyStr(ctx, snapshot, "processes", list);
    monitor_number(ctx, snapshot, "ticksPerSecond", sysconf(_SC_CLK_TCK));
}

JSValue js_monitor_snapshot(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    JSValue snapshot = JS_NewObject(ctx);
    JSValue cores = JS_NewArray(ctx);
    JS_SetPropertyStr(ctx, snapshot, "cores", JS_DupValue(ctx, cores));
    FILE *file = fopen("/proc/stat", "r");
    char line[256];
    if (file) {
        while (fgets(line, sizeof(line), file) && !strncmp(line, "cpu", 3)) {
            unsigned long long user, nice, system, idle, wait, irq, softirq, steal;
            unsigned int cpu;
            char label[16];
            if (sscanf(line, "%15s %llu %llu %llu %llu %llu %llu %llu %llu",
                       label, &user, &nice, &system, &idle, &wait, &irq, &softirq, &steal) != 9)
                continue;
            int aggregate = !strcmp(label, "cpu");
            if (!aggregate && (sscanf(label, "cpu%u", &cpu) != 1 || cpu >= 32)) continue;
            JSValue row = JS_NewObject(ctx);
            monitor_number(ctx, row, "total", user + nice + system + idle + wait + irq + softirq + steal);
            monitor_number(ctx, row, "idle", idle + wait);
            if (aggregate) JS_SetPropertyStr(ctx, snapshot, "cpu", row);
            else {
                monitor_number(ctx, row, "mhz", monitor_frequency(cpu));
                JS_SetPropertyUint32(ctx, cores, cpu, row);
            }
        }
        fclose(file);
    }
    JS_FreeValue(ctx, cores);
    monitor_number(ctx, snapshot, "configured", sysconf(_SC_NPROCESSORS_CONF));
    file = fopen("/proc/meminfo", "r");
    if (file) {
        while (fgets(line, sizeof(line), file)) {
            char name[32];
            unsigned long value;
            if (sscanf(line, "%31[^:]: %lu", name, &value) != 2) continue;
            if (!strcmp(name, "MemTotal") || !strcmp(name, "MemAvailable") ||
                !strcmp(name, "MemFree") || !strcmp(name, "AnonPages") ||
                !strcmp(name, "Cached") || !strcmp(name, "Buffers") ||
                !strcmp(name, "Shmem") || !strcmp(name, "Slab") ||
                !strcmp(name, "KernelStack") || !strcmp(name, "PageTables") ||
                !strcmp(name, "SwapTotal") || !strcmp(name, "SwapFree"))
                monitor_number(ctx, snapshot, name, value);
        }
        fclose(file);
    }
    if (argc && JS_ToBool(ctx, argv[0])) monitor_processes(ctx, snapshot);
    return snapshot;
}
