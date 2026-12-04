#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <unistd.h>

#define KGSL_IOCTL_TYPE 0x09
#define KGSL_PROP_DEVICE_INFO 0x01
#define IOCTL_KGSL_DEVICE_GETPROPERTY \
  _IOWR(KGSL_IOCTL_TYPE, 0x02, struct kgsl_device_getproperty)

struct kgsl_devinfo {
  unsigned int device_id;
  unsigned int chip_id;
  unsigned int mmu_enabled;
  unsigned long gmem_gpubaseaddr;
  unsigned int gpu_id;
  size_t gmem_sizebytes;
};

struct kgsl_device_getproperty {
  unsigned int type;
  void *value;
  size_t sizebytes;
};

_Static_assert(sizeof(struct kgsl_devinfo) == 24, "unexpected ARM32 KGSL ABI");
_Static_assert(sizeof(struct kgsl_device_getproperty) == 12, "unexpected ARM32 ioctl ABI");

enum {
  FRAME_WORDS = 7,
  APP_FRAME_WIDTH = 256,
  APP_FRAME_IMAGE_HEIGHT = 256,
  APP_FRAME_META_ROWS = 7,
  APP_FRAME_HEIGHT = APP_FRAME_IMAGE_HEIGHT + APP_FRAME_META_ROWS,
  APP_FRAME_BYTES = APP_FRAME_WIDTH * APP_FRAME_HEIGHT * 4,
};
int kgsl_circle_main(void);
int kgsl_draw_circle_rgba(uint32_t *pixels, uint32_t width, uint32_t height,
                          uint32_t *written_pixels);
static uint32_t *surface;
static int standalone;

static void mark_stage(const char *stage) {
  if (!standalone) return;
  FILE *report = fopen("/tmp/kgsl-probe-stage.txt", "a");
  if (report) {
    fprintf(report, "%s\n", stage);
    fclose(report);
  }
  printf("%s\n", stage);
  fflush(stdout);
}

static int ensure_device_node(void) {
  struct stat st;
  if (stat("/dev/kgsl-3d0", &st) == 0)
    return S_ISCHR(st.st_mode) ? 0 : EEXIST;

  FILE *device = fopen("/sys/class/kgsl/kgsl-3d0/dev", "r");
  if (!device) return errno;
  unsigned int major_number, minor_number;
  int parsed = fscanf(device, "%u:%u", &major_number, &minor_number);
  fclose(device);
  if (parsed != 2) return EINVAL;

  if (mknod("/dev/kgsl-3d0", S_IFCHR | 0600,
            makedev(major_number, minor_number)) < 0 && errno != EEXIST)
    return errno;
  return 0;
}

static void probe_kgsl(void) {
  memset(surface, 0, FRAME_WORDS * sizeof(*surface));
  surface[0] = 1;

  mark_stage("starting KGSL probe");
  int error = ensure_device_node();
  if (error) {
    surface[1] = (uint32_t)error;
    return;
  }

  mark_stage("device node ready; opening /dev/kgsl-3d0");
  int fd = open("/dev/kgsl-3d0", O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    surface[1] = (uint32_t)errno;
    return;
  }

  mark_stage("device open succeeded; preparing property query");
  struct kgsl_devinfo info;
  memset(&info, 0, sizeof(info));
  struct kgsl_device_getproperty property = {
    .type = KGSL_PROP_DEVICE_INFO,
    .value = &info,
    .sizebytes = sizeof(info),
  };
  mark_stage("issuing read-only KGSL_DEVICE_GETPROPERTY ioctl");
  int result = ioctl(fd, IOCTL_KGSL_DEVICE_GETPROPERTY, &property);
  mark_stage("property ioctl returned");
  int saved_errno = errno;
  close(fd);

  if (result < 0) {
    surface[0] = 2;
    surface[1] = (uint32_t)saved_errno;
    return;
  }

  surface[0] = 3;
  surface[2] = info.device_id;
  surface[3] = info.chip_id;
  surface[4] = info.mmu_enabled;
  surface[5] = info.gpu_id;
  surface[6] = (uint32_t)info.gmem_sizebytes;
}

static void write_circle_report(int error, uint32_t written_pixels) {
  FILE *report = fopen("/tmp/kgsl-circle-app-result.txt", "w");
  if (!report) return;
  if (error == 0)
    fprintf(report, "KGSL_APP_CIRCLE_OK width=%u height=%u pixels=%u\n",
            APP_FRAME_WIDTH, APP_FRAME_IMAGE_HEIGHT, written_pixels);
  else
    fprintf(report, "KGSL_APP_CIRCLE_FAILED errno=%d\n", error);
  fclose(report);
}

static void write_report(void) {
  FILE *report = fopen("/tmp/kgsl-probe-result.txt", "w");
  if (!report) return;
  if (surface[0] == 3) {
    fprintf(report, "KGSL_IOCTL_OK device=%u chip=0x%08x mmu=%u gpu_id=%u gmem=%u\n",
            surface[2], surface[3], surface[4], surface[5], surface[6]);
  } else {
    fprintf(report, "KGSL_IOCTL_FAILED stage=%s errno=%u\n",
            surface[0] == 1 ? "open" : "ioctl", surface[1]);
  }
  fclose(report);
}

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--draw-circle"))
    return kgsl_circle_main();

  if (argc == 2 && !strcmp(argv[1], "--cli")) {
    standalone = 1;
    unlink("/tmp/kgsl-probe-stage.txt");
    uint32_t result[FRAME_WORDS] = {0};
    surface = result;
    probe_kgsl();
    write_report();
    if (surface[0] == 3) {
      printf("KGSL_IOCTL_OK device=%u chip=0x%08x mmu=%u gpu_id=%u gmem=%u\n",
             surface[2], surface[3], surface[4], surface[5], surface[6]);
      return 0;
    }
    printf("KGSL_IOCTL_FAILED stage=%s errno=%u\n",
           surface[0] == 1 ? "open" : "ioctl", surface[1]);
    return 1;
  }

  surface = mmap(NULL, APP_FRAME_BYTES, PROT_READ | PROT_WRITE,
                 MAP_SHARED, 4, 0);
  if (surface == MAP_FAILED) return 1;
  close(4);

  int tested = 0;
  for (;;) {
    uint32_t request;
    ssize_t received;
    do {
      received = recv(3, &request, sizeof(request), MSG_TRUNC);
    } while (received < 0 && errno == EINTR);
    if (received != sizeof(request)) break;

    if (!tested) {
      memset(surface, 0, APP_FRAME_BYTES);
      probe_kgsl();
      uint32_t written_pixels = 0;
      int draw_error = surface[0] == 3
          ? kgsl_draw_circle_rgba(surface + APP_FRAME_WIDTH * APP_FRAME_META_ROWS,
                                  APP_FRAME_WIDTH, APP_FRAME_IMAGE_HEIGHT,
                                  &written_pixels)
          : (int)surface[1];
      surface[7] = (uint32_t)draw_error;
      surface[8] = written_pixels;
      write_report();
      write_circle_report(draw_error, written_pixels);
      tested = 1;
    }

    unsigned char ready = 1;
    ssize_t sent;
    do {
      sent = send(3, &ready, sizeof(ready), MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);
    if (sent != sizeof(ready)) break;
  }

  munmap(surface, APP_FRAME_BYTES);
  return 0;
}
