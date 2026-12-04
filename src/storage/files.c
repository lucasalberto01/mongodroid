#include "files.h"
#include "system/settings.h"
#include "usb/storage.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <dirent.h>

/* Walk from the persistent home directory without following symlinks. */
int file_component(const char *name) {
    return *name && strlen(name) <= 255 && !strchr(name, '/') &&
           strcmp(name, ".") && strcmp(name, "..");
}

/* The USB volume is only reachable while the PC mode is off. */
static int files_via_usb(const char *path) {
    return !strncmp(path, "/usb", 4) && (path[4] == 0 || path[4] == '/');
}

static int files_sync(int fd) {
    if (fsync(fd) == 0) return 1;
    return errno == EINVAL || errno == ENOTSUP || errno == EROFS;
}

static int files_rename(int fd, const char *name, int target, const char *target_name) {
    if (syscall(SYS_renameat2, fd, name, target, target_name, 1u) == 0) return 1;
    if (errno != EINVAL && errno != ENOSYS && errno != ENOTSUP) return 0;
    struct stat existing;
    if (fstatat(target, target_name, &existing, AT_SYMLINK_NOFOLLOW) == 0) {
        errno = EEXIST;
        return 0;
    }
    if (errno != ENOENT) return 0;
    return renameat(fd, name, target, target_name) == 0;
}

static int files_copy_data(int source, int target) {
    char buffer[32768];
    for (;;) {
        ssize_t count = read(source, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return count == 0;
        for (ssize_t offset = 0; offset < count;) {
            ssize_t written = write(target, buffer + offset, count - offset);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) return 0;
            offset += written;
        }
    }
}

/* Publish the copy only after its contents are on disk. */
static int files_copy(int dir, const char *name, const struct stat *info,
                      int target, const char *target_name, int move) {
    int source = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (source < 0) return 0;
    struct stat original;
    int ok = 0;
    if (fstat(source, &original) || !S_ISREG(original.st_mode) ||
        original.st_dev != info->st_dev || original.st_ino != info->st_ino) goto done;

    static atomic_uint copy_sequence;
    char temporary[48];
    int output;
    do {
        snprintf(temporary, sizeof(temporary), ".hello-copy-%x-%x.tmp",
                 (unsigned)getpid(), atomic_fetch_add(&copy_sequence, 1));
        output = openat(target, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    } while (output < 0 && errno == EEXIST);
    if (output < 0) goto done;

    ok = files_copy_data(source, output) && fsync(output) == 0;
    if (close(output) < 0) ok = 0;
    if (ok) ok = files_rename(target, temporary, target, target_name);
    if (!ok) {
        unlinkat(target, temporary, 0);
        goto done;
    }
    ok = fsync(target) == 0;
    if (!ok && (errno == EINVAL || errno == ENOTSUP))
        ok = syscall(SYS_syncfs, target) == 0;
    if (ok && move) {
        struct stat current;
        ok = fstatat(dir, name, &current, AT_SYMLINK_NOFOLLOW) == 0 &&
             current.st_dev == original.st_dev && current.st_ino == original.st_ino &&
             unlinkat(dir, name, 0) == 0 && files_sync(dir);
    }
done:
    close(source);
    return ok;
}

int files_directory(const char *path) {
    int fd;
    if (files_via_usb(path)) {
        // USB ownership and its lock belong to PID 1; app processes only use home.
        if (getpid() != 1) return -1;
        pthread_mutex_lock(&storage_lock);
        fd = !storage_state_value() && storage_phone_mount()
             ? open(STORAGE_MOUNTPOINT, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)
             : -1;
        pthread_mutex_unlock(&storage_lock);
        path += 4;
        if (*path == '/') path++;
    } else {
        fd = open("/home", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    }
    while (fd >= 0 && *path) {
        size_t length = strcspn(path, "/");
        char name[256];
        int next = -1;
        if (length < sizeof(name)) {
            memcpy(name, path, length);
            name[length] = 0;
            if (file_component(name))
                next = openat(fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        }
        close(fd);
        fd = next;
        path += length;
        if (*path == '/') path++;
    }
    return fd;
}

JSValue js_files(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    if (argc < 2 || argc > 5) return JS_NULL;
    const char *args[5] = {0};
    int fd = -1;
    JSValue result = JS_NULL;
    size_t sizes[5];
    for (int i = 0; i < argc; i++) {
        args[i] = JS_ToCStringLen(ctx, &sizes[i], argv[i]);
        if (!args[i]) { result = JS_EXCEPTION; goto done; }
        if (strlen(args[i]) != sizes[i]) goto done;
    }
    const char *op = args[0];
    fd = files_directory(args[1]);
    if (fd < 0) goto done;
    if (!strcmp(op, "list") && argc == 2) {
        DIR *directory = fdopendir(fd);
        if (!directory) goto done;
        fd = -1;
        result = JS_NewArray(ctx);
        struct dirent *entry;
        unsigned int index = 0;
        while ((entry = readdir(directory))) {
            struct stat info;
            if (!file_component(entry->d_name) ||
                fstatat(dirfd(directory), entry->d_name, &info, AT_SYMLINK_NOFOLLOW) ||
                (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode))) continue;
            JSValue row = JS_NewObject(ctx);
            JS_SetPropertyStr(ctx, row, "name", JS_NewString(ctx, entry->d_name));
            JS_SetPropertyStr(ctx, row, "directory", JS_NewBool(ctx, S_ISDIR(info.st_mode)));
            JS_SetPropertyStr(ctx, row, "size", JS_NewFloat64(ctx, info.st_size));
            JS_SetPropertyUint32(ctx, result, index++, row);
        }
        closedir(directory);
        goto done;
    }
    if (argc < 3 || !file_component(args[2])) goto done;
    const char *name = args[2];
    if (!strcmp(op, "mkdir") && argc == 3) {
        result = JS_NewBool(ctx, mkdirat(fd, name, 0700) == 0 && files_sync(fd));
        goto done;
    }
    if (!strcmp(op, "create") && argc == 3) {
        int file = openat(fd, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        int ok = 0;
        if (file >= 0) {
            ok = files_sync(file);
            if (close(file) < 0) ok = 0;
        }
        result = JS_NewBool(ctx, ok && files_sync(fd));
        goto done;
    }
    struct stat info;
    if (fstatat(fd, name, &info, AT_SYMLINK_NOFOLLOW) ||
        (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode))) goto done;
    if (!strcmp(op, "delete") && argc == 3) {
        result = JS_NewBool(ctx, unlinkat(fd, name, S_ISDIR(info.st_mode) ? AT_REMOVEDIR : 0) == 0 &&
                                 files_sync(fd));
    } else if (argc == 5 && file_component(args[4]) &&
               (!strcmp(op, "move") || !strcmp(op, "copy"))) {
        int target = files_directory(args[3]);
        if (target >= 0) {
            int move = !strcmp(op, "move");
            int ok = move && files_rename(fd, name, target, args[4]);
            if (ok) ok = files_sync(fd) && files_sync(target);
            else if (S_ISREG(info.st_mode) && (!move || errno == EXDEV))
                ok = files_copy(fd, name, &info, target, args[4], move);
            result = JS_NewBool(ctx, ok);
            close(target);
        }
    } else if (!strcmp(op, "read") && argc == 3 && S_ISREG(info.st_mode)) {
        int file = openat(fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if (file >= 0) {
            char buffer[8193];
            ssize_t size = read(file, buffer, sizeof(buffer));
            if (size >= 0 && size <= 8192 && !memchr(buffer, 0, size))
                result = JS_NewStringLen(ctx, buffer, size);
            close(file);
        }
    } else if (!strcmp(op, "write") && argc == 4 && S_ISREG(info.st_mode) && sizes[3] <= 8192) {
        const char *temporary = ".hello-edit.tmp";
        int file = openat(fd, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (file >= 0) {
            int ok = write(file, args[3], sizes[3]) == (ssize_t)sizes[3] && files_sync(file);
            if (close(file) < 0) ok = 0;
            if (ok) ok = renameat(fd, temporary, fd, name) == 0;
            if (!ok) unlinkat(fd, temporary, 0);
            result = JS_NewBool(ctx, ok && files_sync(fd));
        }
    }
done:
    if (fd >= 0) close(fd);
    for (int i = 0; i < argc; i++) if (args[i]) JS_FreeCString(ctx, args[i]);
    return result;
}
