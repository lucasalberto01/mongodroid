#include "storage.h"
#include "system/platform.h"
#include "system/settings.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

/*
 * USB pendrive mode.
 *
 * The shared volume is a FAT16 image kept on the cache partition. When the
 * pendrive is off, the phone mounts that image at /mnt/usb and the Files app
 * can browse it. When the pendrive is on, the image is unmounted from the
 * phone and exported to the PC through the kernel mass storage gadget, so
 * only one side can touch the filesystem at a time.
 */

#define STORAGE_PATH SETTINGS_PATH "/storage.img"
#define STORAGE_SIZE (16ull * 1024 * 1024)
#define STORAGE_LABEL "HELLO"

/* Layout for the 16 MiB FAT16 image: 1 KiB clusters. */
#define STORAGE_SECTOR 512u
#define STORAGE_SECTORS ((unsigned)(STORAGE_SIZE / STORAGE_SECTOR))
#define STORAGE_RESERVED 4u
#define STORAGE_ROOT_ENTRIES 512u
#define STORAGE_ROOT_SECTORS ((STORAGE_ROOT_ENTRIES * 32u) / STORAGE_SECTOR)
#define STORAGE_FAT_SECTORS 64u
#define STORAGE_CLUSTERS \
    ((STORAGE_SECTORS - STORAGE_RESERVED - STORAGE_ROOT_SECTORS - 2 * STORAGE_FAT_SECTORS) / 2)

#ifndef LOOP_SET_FD
#define LOOP_SET_FD 0x4C00
#endif
#ifndef LOOP_CLR_FD
#define LOOP_CLR_FD 0x4C01
#endif
#ifndef LOOP_CTL_GET_FREE
#define LOOP_CTL_GET_FREE 0x4C82
#endif

struct storage_loop_info {
    uint64_t lo_device, lo_inode, lo_rdevice, lo_offset, lo_sizelimit;
    uint32_t lo_number, lo_encrypt_type, lo_encrypt_key_size, lo_flags;
    uint8_t lo_file_name[64], lo_crypt_name[64], lo_encrypt_key[32];
    uint64_t lo_init[2];
};
#ifndef LOOP_SET_STATUS64
#define LOOP_SET_STATUS64 0x4C04
#endif
#ifndef LO_FLAGS_AUTOCLEAR
#define LO_FLAGS_AUTOCLEAR 4
#endif

#define STORAGE_FUNCTION STORAGE_USB_GADGET "/functions/mass_storage.usb0"
#define STORAGE_LUN_FILE STORAGE_FUNCTION "/lun.0/file"

static atomic_int storage_state;
atomic_int storage_available;
atomic_int storage_failure;
atomic_int storage_errno;
pthread_mutex_t storage_lock = PTHREAD_MUTEX_INITIALIZER;
static int storage_loop_index = -1;

static void storage_fail(int step) {
    int error = step ? errno : 0;
    atomic_store(&storage_errno, error);
    atomic_store(&storage_failure, step);
    if (step) {
        char message[96];
        snprintf(message, sizeof(message), "HELLO_INIT: pendrive failure step=%d errno=%d\n", step, error);
        klog(message);
    }
}

/* ---- FAT16 image ------------------------------------------------------ */

static void storage_put16(unsigned char *p, unsigned int value) {
    p[0] = value & 0xff;
    p[1] = (value >> 8) & 0xff;
}

static void storage_put32(unsigned char *p, unsigned int value) {
    p[0] = value & 0xff;
    p[1] = (value >> 8) & 0xff;
    p[2] = (value >> 16) & 0xff;
    p[3] = (value >> 24) & 0xff;
}

static int storage_write_at(int fd, const void *data, size_t size, off_t offset) {
    const unsigned char *bytes = data;
    while (size) {
        ssize_t written = pwrite(fd, bytes, size, offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return 0;
        bytes += written;
        size -= (size_t)written;
        offset += written;
    }
    return 1;
}

static int storage_format(int fd) {
    unsigned char sector[STORAGE_SECTOR];
    memset(sector, 0, sizeof(sector));
    sector[0] = 0xeb;
    sector[1] = 0x3c;
    sector[2] = 0x90;
    memcpy(sector + 3, "MSWIN4.1", 8);
    storage_put16(sector + 11, STORAGE_SECTOR);
    sector[13] = 2; /* sectors per cluster: 1 KiB */
    storage_put16(sector + 14, STORAGE_RESERVED);
    sector[16] = 2; /* number of FATs */
    storage_put16(sector + 17, STORAGE_ROOT_ENTRIES);
    storage_put16(sector + 19, STORAGE_SECTORS < 65536 ? STORAGE_SECTORS : 0);
    sector[21] = 0xf8;
    storage_put16(sector + 22, STORAGE_FAT_SECTORS);
    storage_put16(sector + 24, 32); /* sectors per track */
    storage_put16(sector + 26, 64); /* heads */
    storage_put32(sector + 28, 0);  /* hidden sectors */
    storage_put32(sector + 32, STORAGE_SECTORS >= 65536 ? STORAGE_SECTORS : 0);
    sector[36] = 0x80; /* drive number */
    sector[38] = 0x29; /* extended boot signature */
    storage_put32(sector + 39, 0x484c3031);
    memcpy(sector + 43, STORAGE_LABEL "          ", 11);
    memcpy(sector + 54, "FAT16   ", 8);
    sector[510] = 0x55;
    sector[511] = 0xaa;
    if (!storage_write_at(fd, sector, sizeof(sector), 0)) return 0;

    unsigned char fat_sector[STORAGE_SECTOR];
    memset(fat_sector, 0, sizeof(fat_sector));
    storage_put16(fat_sector + 0, 0xfff8);
    storage_put16(fat_sector + 2, 0xffff);
    for (unsigned int fat = 0; fat < 2; fat++) {
        off_t base = (off_t)(STORAGE_RESERVED + fat * STORAGE_FAT_SECTORS) * STORAGE_SECTOR;
        if (!storage_write_at(fd, fat_sector, sizeof(fat_sector), base)) return 0;
    }

    unsigned char entry[32];
    memset(entry, 0, sizeof(entry));
    memcpy(entry, STORAGE_LABEL "          ", 11);
    entry[11] = 0x08; /* volume label */
    off_t root = (off_t)(STORAGE_RESERVED + 2 * STORAGE_FAT_SECTORS) * STORAGE_SECTOR;
    if (!storage_write_at(fd, entry, sizeof(entry), root)) return 0;
    return fsync(fd) == 0;
}

static int storage_image_ready(void) {
    struct stat info;
    return !lstat(STORAGE_PATH, &info) && S_ISREG(info.st_mode) &&
           info.st_size == (off_t)STORAGE_SIZE;
}

static int storage_create_image(void) {
    if (storage_image_ready()) return 1;
    struct stat existing;
    if (lstat(STORAGE_PATH, &existing) == 0) {
        errno = EEXIST;
        storage_fail(10);
        return 0;
    }
    char temporary[64];
    snprintf(temporary, sizeof(temporary), "%s.%u", STORAGE_PATH, (unsigned)getpid());
    int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        storage_fail(10);
        return 0;
    }
    int ok = ftruncate(fd, STORAGE_SIZE) == 0 && storage_format(fd);
    if (close(fd) < 0) ok = 0;
    if (!ok) {
        storage_fail(11);
        unlink(temporary);
        return 0;
    }
    if (rename(temporary, STORAGE_PATH) < 0) {
        storage_fail(12);
        unlink(temporary);
        return 0;
    }
    storage_fail(0);
    return 1;
}

/* ---- Loop mount on the phone ----------------------------------------- */

static int storage_loop_node(unsigned int index, char *path, size_t capacity) {
    snprintf(path, capacity, "/dev/loop%u", index);
    if (access(path, F_OK) == 0) return 1;
    char sysfs[64];
    snprintf(sysfs, sizeof(sysfs), "/sys/class/block/loop%u/dev", index);
    FILE *file = fopen(sysfs, "r");
    if (!file) return 0;
    unsigned int major_number, minor_number;
    int found = fscanf(file, "%u:%u", &major_number, &minor_number);
    fclose(file);
    if (found != 2) return 0;
    if (mknod(path, S_IFBLK | 0600, makedev(major_number, minor_number)) < 0 && errno != EEXIST)
        return 0;
    return 1;
}

static int storage_mount_phone(void) {
    if ((mkdir("/mnt", 0755) < 0 && errno != EEXIST) ||
        (mkdir(STORAGE_MOUNTPOINT, 0700) < 0 && errno != EEXIST)) {
        storage_fail(18);
        return 0;
    }
    struct stat mounted;
    if (stat(STORAGE_MOUNTPOINT, &mounted) == 0 && mounted.st_dev != 0) {
        struct stat root;
        if (stat("/", &root) == 0 && mounted.st_dev != root.st_dev) return 1; /* already mounted */
    }
    if (access("/dev/loop-control", F_OK) < 0) {
        char sysfs[64];
        snprintf(sysfs, sizeof(sysfs), "/sys/class/misc/loop-control/dev");
        FILE *file = fopen(sysfs, "r");
        unsigned int major_number = 0, minor_number = 0;
        int found = file ? fscanf(file, "%u:%u", &major_number, &minor_number) : 0;
        if (file) fclose(file);
        if (found == 2 && mknod("/dev/loop-control", S_IFCHR | 0600,
                                makedev(major_number, minor_number)) < 0 && errno != EEXIST) {
            storage_fail(19);
            return 0;
        }
    }
    int control = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
    if (control < 0) {
        storage_fail(20);
        return 0;
    }
    int index = ioctl(control, LOOP_CTL_GET_FREE);
    close(control);
    if (index < 0) {
        storage_fail(21);
        return 0;
    }
    char node[32];
    if (!storage_loop_node((unsigned)index, node, sizeof(node))) {
        storage_fail(22);
        return 0;
    }
    int image = open(STORAGE_PATH, O_RDWR | O_CLOEXEC);
    if (image < 0) {
        storage_fail(23);
        return 0;
    }
    int loop = open(node, O_RDWR | O_CLOEXEC);
    if (loop < 0) {
        storage_fail(24);
        close(image);
        return 0;
    }
    if (ioctl(loop, LOOP_SET_FD, image) < 0) {
        storage_fail(25);
        close(loop);
        close(image);
        return 0;
    }
    close(image);
    if (mount(node, STORAGE_MOUNTPOINT, "vfat", MS_NOSUID | MS_NODEV | MS_NOATIME, "umask=077") < 0) {
        storage_fail(26);
        ioctl(loop, LOOP_CLR_FD, 0);
        close(loop);
        return 0;
    }
    storage_loop_index = index;
    close(loop);
    klog("HELLO_INIT: pendrive image mounted at /mnt/usb\n");
    return 1;
}

static int storage_unmount_phone(void) {
    if (umount(STORAGE_MOUNTPOINT) < 0 && errno != EINVAL && errno != ENOENT) {
        storage_fail(30);
        return 0;
    }
    if (storage_loop_index >= 0) {
        char node[32];
        if (storage_loop_node((unsigned)storage_loop_index, node, sizeof(node))) {
            int loop = open(node, O_RDWR | O_CLOEXEC);
            if (loop >= 0) {
                ioctl(loop, LOOP_CLR_FD, 0);
                close(loop);
            }
        }
        storage_loop_index = -1;
    }
    return 1;
}

/* ---- Gadget and persisted state -------------------------------------- */

static int storage_write_state(int enabled) {
    if (settings_dir < 0) return 0;
    int fd = openat(settings_dir, "storage.state",
                    O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    int ok = write(fd, enabled ? "1\n" : "0\n", 2) == 2 && fsync(fd) == 0;
    if (close(fd) < 0) ok = 0;
    return ok;
}

static int storage_saved_state(void) {
    char value[8];
    if (settings_dir < 0) return 0;
    int fd = openat(settings_dir, "storage.state", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t size = read(fd, value, sizeof(value) - 1);
    close(fd);
    if (size <= 0) return 0;
    value[size] = 0;
    return value[0] == '1';
}

/* Configure an empty removable drive before binding the composite gadget. */
int storage_gadget_setup(void) {
    if (mkdir(STORAGE_FUNCTION, 0755) < 0 && errno != EEXIST) {
        storage_fail(40);
        return 0;
    }
    if (!write_str_file(STORAGE_FUNCTION "/stall", "0\n") ||
        !write_str_file(STORAGE_FUNCTION "/lun.0/cdrom", "0\n") ||
        !write_str_file(STORAGE_FUNCTION "/lun.0/ro", "0\n") ||
        !write_str_file(STORAGE_FUNCTION "/lun.0/removable", "1\n")) {
        storage_fail(41);
        return 0;
    }
    if (symlink(STORAGE_FUNCTION, STORAGE_LINK) < 0 && errno != EEXIST) {
        storage_fail(42);
        return 0;
    }
    return 1;
}

int storage_set_mode(int enabled) {
    pthread_mutex_lock(&storage_lock);
    int ok = 0;
    if (enabled) {
        if (!atomic_load(&storage_available)) {
            errno = ENODEV;
            storage_fail(43);
            goto out;
        }
        if (atomic_load(&storage_state)) {
            ok = 1;
            goto out;
        }
        if (!storage_create_image() || !storage_unmount_phone()) goto out;
        if (!write_str_file(STORAGE_LUN_FILE, STORAGE_PATH "\n")) {
            int error = errno;
            storage_mount_phone();
            errno = error;
            storage_fail(44);
            goto out;
        }
        atomic_store(&storage_state, 1);
        klog("HELLO_INIT: pendrive exported to the PC\n");
    } else {
        if (atomic_load(&storage_state) && !write_str_file(STORAGE_LUN_FILE, "\n")) {
            storage_fail(50);
            goto out;
        }
        atomic_store(&storage_state, 0);
    }
    ok = storage_write_state(enabled);
    storage_fail(ok ? 0 : 51);
    if (!enabled && storage_image_ready() && !storage_mount_phone()) ok = 0;
out:
    pthread_mutex_unlock(&storage_lock);
    return ok;
}

/* Called once the ACM serial link is bound. */
void storage_boot(void) {
    if (!storage_image_ready()) return;
    if (storage_saved_state()) storage_set_mode(1);
    pthread_mutex_lock(&storage_lock);
    if (!atomic_load(&storage_state)) storage_mount_phone();
    pthread_mutex_unlock(&storage_lock);
}

int storage_state_value(void) {
    return atomic_load(&storage_state);
}

int storage_phone_mount(void) {
    struct stat mounted, root;
    if (stat(STORAGE_MOUNTPOINT, &mounted) < 0 || stat("/", &root) < 0) return 0;
    return mounted.st_dev != root.st_dev;
}

JSValue js_storage(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
    int32_t requested = -1;
    if (argc >= 1 && !JS_IsUndefined(argv[0]) && !JS_IsNull(argv[0])) {
        if (JS_ToInt32(ctx, &requested, argv[0])) return JS_EXCEPTION;
    }
    if (requested == 0 || requested == 1) return JS_NewBool(ctx, storage_set_mode(requested));
    return JS_NewInt32(ctx, storage_state_value());
}
