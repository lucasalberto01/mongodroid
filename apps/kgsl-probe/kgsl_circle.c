#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602
#define KGSL_IOCTL_TYPE 0x09
#define KGSL_CONTEXT_NO_GMEM_ALLOC 0x00000002u
#define KGSL_CONTEXT_PREAMBLE 0x00000010u
#define KGSL_CONTEXT_SUBMIT_IB_LIST 0x00000004u
#define KGSL_GPUMEM_CACHE_TO_GPU 0x1u
#define KGSL_GPUMEM_CACHE_FROM_GPU 0x2u
#define KGSL_GPUMEM_CACHE_RANGE (1u << 31)
#define KGSL_MEM_PAGE_SIZE 4096u
#define CP_MEM_WRITE 0x3du
#define CIRCLE_THICKNESS 8u

struct fb_bitfield {
  uint32_t offset, length, msb_right;
};

struct fb_var_screeninfo {
  uint32_t xres, yres, xres_virtual, yres_virtual;
  uint32_t xoffset, yoffset;
  uint32_t bits_per_pixel, grayscale;
  struct fb_bitfield red, green, blue, transp;
  uint32_t nonstd, activate, height, width, accel_flags;
  uint32_t pixclock, left_margin, right_margin, upper_margin, lower_margin;
  uint32_t hsync_len, vsync_len, sync, vmode, rotate, colorspace;
  uint32_t reserved[4];
};

struct fb_fix_screeninfo {
  char id[16];
  uint32_t smem_start, smem_len;
  uint32_t type, type_aux, visual;
  uint16_t xpanstep, ypanstep, ywrapstep, pad;
  uint32_t line_length;
  uint32_t mmio_start, mmio_len, accel;
  uint16_t capabilities;
  uint16_t reserved[2];
};

struct kgsl_gpumem_alloc_id {
  uint32_t id, flags;
  size_t size, mmapsize;
  unsigned long gpuaddr;
  unsigned long __pad[2];
};

struct kgsl_gpumem_free_id {
  uint32_t id, __pad;
};

struct kgsl_gpumem_sync_cache {
  unsigned long gpuaddr;
  uint32_t id, op;
  size_t offset, length;
};

struct kgsl_drawctxt_create {
  uint32_t flags, drawctxt_id;
};

struct kgsl_drawctxt_destroy {
  uint32_t drawctxt_id;
};

struct kgsl_ibdesc {
  unsigned long gpuaddr;
  unsigned long __pad;
  size_t sizedwords;
  uint32_t ctrl;
};

struct kgsl_ringbuffer_issueibcmds {
  uint32_t drawctxt_id;
  unsigned long ibdesc_addr;
  uint32_t numibs, timestamp, flags;
};

struct kgsl_device_waittimestamp_ctxtid {
  uint32_t context_id, timestamp, timeout;
};

#define IOCTL_KGSL_DRAWCTXT_CREATE \
  _IOWR(KGSL_IOCTL_TYPE, 0x13, struct kgsl_drawctxt_create)
#define IOCTL_KGSL_DRAWCTXT_DESTROY \
  _IOW(KGSL_IOCTL_TYPE, 0x14, struct kgsl_drawctxt_destroy)
#define IOCTL_KGSL_RINGBUFFER_ISSUEIBCMDS \
  _IOWR(KGSL_IOCTL_TYPE, 0x10, struct kgsl_ringbuffer_issueibcmds)
#define IOCTL_KGSL_DEVICE_WAITTIMESTAMP_CTXTID \
  _IOW(KGSL_IOCTL_TYPE, 0x07, struct kgsl_device_waittimestamp_ctxtid)
#define IOCTL_KGSL_GPUMEM_ALLOC_ID \
  _IOWR(KGSL_IOCTL_TYPE, 0x34, struct kgsl_gpumem_alloc_id)
#define IOCTL_KGSL_GPUMEM_FREE_ID \
  _IOWR(KGSL_IOCTL_TYPE, 0x35, struct kgsl_gpumem_free_id)
#define IOCTL_KGSL_GPUMEM_SYNC_CACHE \
  _IOW(KGSL_IOCTL_TYPE, 0x37, struct kgsl_gpumem_sync_cache)

_Static_assert(sizeof(unsigned long) == 4, "KGSL test requires the ARM32 ABI");
_Static_assert(sizeof(struct fb_var_screeninfo) == 160, "unexpected fb var ABI");
_Static_assert(sizeof(struct fb_fix_screeninfo) == 68, "unexpected fb fix ABI");
_Static_assert(sizeof(struct kgsl_gpumem_alloc_id) == 28, "unexpected KGSL alloc ABI");
_Static_assert(sizeof(struct kgsl_gpumem_sync_cache) == 20, "unexpected KGSL cache ABI");
_Static_assert(sizeof(struct kgsl_ibdesc) == 16, "unexpected KGSL IB ABI");
_Static_assert(sizeof(struct kgsl_ringbuffer_issueibcmds) == 20,
               "unexpected KGSL submit ABI");
_Static_assert(sizeof(struct kgsl_device_waittimestamp_ctxtid) == 12,
               "unexpected KGSL wait ABI");

struct gpu_memory {
  struct kgsl_gpumem_alloc_id alloc;
  void *cpu;
};

static unsigned int odd_parity_bit(uint32_t value) {
  value ^= value >> 16;
  value ^= value >> 8;
  value ^= value >> 4;
  return (0x9669u >> (value & 0x0fu)) & 1u;
}

static uint32_t type7_packet(uint32_t opcode, uint32_t payload_dwords) {
  return 0x70000000u | (payload_dwords & 0x3fffu) |
         (odd_parity_bit(payload_dwords) << 15) |
         ((opcode & 0x7fu) << 16) | (odd_parity_bit(opcode) << 23);
}

static uint32_t integer_sqrt(uint32_t value) {
  uint32_t low = 0, high = 1;
  while ((uint64_t)high * high <= value && high < 0x10000u) high <<= 1;
  while (low + 1 < high) {
    uint32_t mid = low + (high - low) / 2;
    if ((uint64_t)mid * mid <= value) low = mid;
    else high = mid;
  }
  return low;
}

static uint32_t pack_channel(uint32_t value, struct fb_bitfield field) {
  if (!field.length) return 0;
  if (field.length < 8) value >>= 8 - field.length;
  else value &= 0xffu;
  return value << field.offset;
}

static uint32_t pack_color(const struct fb_var_screeninfo *mode,
                           uint32_t red, uint32_t green, uint32_t blue) {
  return pack_channel(red, mode->red) | pack_channel(green, mode->green) |
         pack_channel(blue, mode->blue);
}

static int gpu_memory_alloc(int fd, size_t size, struct gpu_memory *memory) {
  memset(memory, 0, sizeof(*memory));
  memory->alloc.size = size;
  if (ioctl(fd, IOCTL_KGSL_GPUMEM_ALLOC_ID, &memory->alloc) < 0)
    return errno;
  if (!memory->alloc.gpuaddr || memory->alloc.mmapsize < size)
    return EINVAL;

  off_t offset = (off_t)memory->alloc.id * KGSL_MEM_PAGE_SIZE;
  memory->cpu = mmap(NULL, memory->alloc.mmapsize, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, offset);
  if (memory->cpu == MAP_FAILED) {
    memory->cpu = NULL;
    return errno;
  }
  return 0;
}

static int gpu_memory_sync(int fd, const struct gpu_memory *memory,
                           uint32_t operation) {
  struct kgsl_gpumem_sync_cache sync = {
    .gpuaddr = memory->alloc.gpuaddr,
    .id = memory->alloc.id,
    .op = KGSL_GPUMEM_CACHE_RANGE | operation,
    .offset = 0,
    .length = memory->alloc.size,
  };
  return ioctl(fd, IOCTL_KGSL_GPUMEM_SYNC_CACHE, &sync) < 0 ? errno : 0;
}

static void gpu_memory_free(int fd, struct gpu_memory *memory) {
  if (memory->cpu)
    munmap(memory->cpu, memory->alloc.mmapsize);
  if (memory->alloc.id) {
    struct kgsl_gpumem_free_id free_id = {.id = memory->alloc.id};
    ioctl(fd, IOCTL_KGSL_GPUMEM_FREE_ID, &free_id);
  }
  memset(memory, 0, sizeof(*memory));
}

static size_t span_dwords(uint32_t pixel_count) {
  return 3u + pixel_count; /* packet header + 64-bit address + pixel data */
}

static void emit_span(uint32_t *commands, size_t *cursor, uint64_t gpuaddr,
                      uint32_t pixel_count, uint32_t color) {
  commands[(*cursor)++] = type7_packet(CP_MEM_WRITE, pixel_count + 2u);
  commands[(*cursor)++] = (uint32_t)gpuaddr;
  commands[(*cursor)++] = (uint32_t)(gpuaddr >> 32);
  for (uint32_t i = 0; i < pixel_count; i++)
    commands[(*cursor)++] = color;
}

static size_t circle_command_size(uint32_t radius, uint32_t thickness) {
  size_t total = 0;
  uint32_t inner_radius = radius > thickness ? radius - thickness : 0;
  for (int32_t dy = -(int32_t)radius; dy <= (int32_t)radius; dy++) {
    uint32_t outer = integer_sqrt(radius * radius - (uint32_t)(dy * dy));
    uint32_t abs_y = (uint32_t)(dy < 0 ? -dy : dy);
    if (abs_y <= inner_radius) {
      uint32_t inner = integer_sqrt(inner_radius * inner_radius - abs_y * abs_y);
      uint32_t width = outer - inner;
      total += 2u * span_dwords(width);
    } else {
      total += span_dwords(2u * outer + 1u);
    }
  }
  return total;
}

static size_t build_circle_commands(uint32_t *commands, uint32_t width,
                                    uint32_t height, uint32_t line_length,
                                    uint32_t yoffset, uint32_t xoffset,
                                    uint64_t surface_gpuaddr, uint32_t color,
                                    uint32_t radius, uint32_t thickness) {
  const uint32_t center_x = width / 2u;
  const uint32_t center_y = height / 2u;
  const uint32_t inner_radius = radius - thickness;
  size_t cursor = 0;

  for (int32_t dy = -(int32_t)radius; dy <= (int32_t)radius; dy++) {
    uint32_t abs_y = (uint32_t)(dy < 0 ? -dy : dy);
    uint32_t outer = integer_sqrt(radius * radius - abs_y * abs_y);
    uint32_t row = center_y + (uint32_t)dy;
    uint64_t row_offset = (uint64_t)(yoffset + row) * line_length +
                          (uint64_t)xoffset * 4u;

    if (abs_y <= inner_radius) {
      uint32_t inner = integer_sqrt(inner_radius * inner_radius - abs_y * abs_y);
      uint32_t span = outer - inner;
      uint32_t left = center_x - outer;
      uint32_t right = center_x + inner + 1u;
      emit_span(commands, &cursor,
                surface_gpuaddr + row_offset + (uint64_t)left * 4u,
                span, color);
      emit_span(commands, &cursor,
                surface_gpuaddr + row_offset + (uint64_t)right * 4u,
                span, color);
    } else {
      uint32_t left = center_x - outer;
      uint32_t span = 2u * outer + 1u;
      emit_span(commands, &cursor,
                surface_gpuaddr + row_offset + (uint64_t)left * 4u,
                span, color);
    }
  }
  return cursor;
}

static int kgsl_draw_circle(void) {
  int result = 1;
  int kgsl_fd = -1, fb_fd = -1;
  void *fb_pixels = MAP_FAILED;
  struct gpu_memory surface = {0}, command_buffer = {0};
  struct kgsl_drawctxt_create context = {
    .flags = KGSL_CONTEXT_PREAMBLE | KGSL_CONTEXT_NO_GMEM_ALLOC,
  };
  int context_created = 0;
  uint32_t *commands = NULL;
  size_t command_count = 0;
  struct fb_var_screeninfo mode;
  struct fb_fix_screeninfo fixed;

  printf("KGSL circle: opening GPU and framebuffer\n");
  kgsl_fd = open("/dev/kgsl-3d0", O_RDWR | O_CLOEXEC);
  if (kgsl_fd < 0) {
    printf("KGSL circle failed: open GPU errno=%d\n", errno);
    goto done;
  }
  fb_fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
  if (fb_fd < 0) {
    printf("KGSL circle failed: open framebuffer errno=%d\n", errno);
    goto done;
  }
  if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &mode) < 0 ||
      ioctl(fb_fd, FBIOGET_FSCREENINFO, &fixed) < 0) {
    printf("KGSL circle failed: framebuffer query errno=%d\n", errno);
    goto done;
  }
  if (mode.bits_per_pixel != 32 || !mode.xres || !mode.yres ||
      fixed.line_length < (mode.xoffset + mode.xres) * 4u ||
      fixed.smem_len < (mode.yoffset + mode.yres) * fixed.line_length) {
    printf("KGSL circle failed: unsupported framebuffer %ux%u bpp=%u stride=%u\n",
           mode.xres, mode.yres, mode.bits_per_pixel, fixed.line_length);
    goto done;
  }

  fb_pixels = mmap(NULL, fixed.smem_len, PROT_READ | PROT_WRITE,
                   MAP_SHARED, fb_fd, 0);
  if (fb_pixels == MAP_FAILED) {
    printf("KGSL circle failed: mmap framebuffer errno=%d\n", errno);
    goto done;
  }

  uint32_t radius = mode.xres < mode.yres ? mode.xres / 5u : mode.yres / 5u;
  if (radius > 160u) radius = 160u;
  if (radius < 12u) {
    printf("KGSL circle failed: screen is too small\n");
    goto done;
  }
  uint32_t thickness = CIRCLE_THICKNESS;
  if (thickness >= radius) thickness = radius / 3u;
  size_t dwords = circle_command_size(radius, thickness) + 1u; /* CP_WAIT_MEM_WRITES */
  if (!dwords || dwords > 0x3fffu * (2u * radius + 1u)) {
    printf("KGSL circle failed: invalid command size\n");
    goto done;
  }

  int error = gpu_memory_alloc(kgsl_fd, fixed.smem_len, &surface);
  if (error) {
    printf("KGSL circle failed: GPU surface allocation errno=%d\n", error);
    goto done;
  }
  size_t command_bytes = dwords * sizeof(uint32_t);
  error = gpu_memory_alloc(kgsl_fd, command_bytes, &command_buffer);
  if (error) {
    printf("KGSL circle failed: command buffer allocation errno=%d\n", error);
    goto done;
  }
  commands = (uint32_t *)malloc(command_bytes);
  if (!commands) {
    printf("KGSL circle failed: host command allocation errno=%d\n", errno);
    goto done;
  }

  /* Preserve the current image in GPU-visible memory before adding the ring. */
  memcpy(surface.cpu, fb_pixels, fixed.smem_len);
  command_count = build_circle_commands(
      commands, mode.xres, mode.yres, fixed.line_length, mode.yoffset,
      mode.xoffset, surface.alloc.gpuaddr,
      pack_color(&mode, 0, 255, 255), radius, thickness);
  commands[command_count++] = type7_packet(0x12u, 0); /* CP_WAIT_MEM_WRITES */
  if (command_count != dwords) {
    printf("KGSL circle failed: command sizing mismatch (%u != %u)\n",
           (unsigned int)command_count, (unsigned int)dwords);
    goto done;
  }
  memcpy(command_buffer.cpu, commands, command_count * sizeof(uint32_t));

  error = gpu_memory_sync(kgsl_fd, &surface, KGSL_GPUMEM_CACHE_TO_GPU);
  if (error) {
    printf("KGSL circle failed: surface cache clean errno=%d\n", error);
    goto done;
  }
  error = gpu_memory_sync(kgsl_fd, &command_buffer, KGSL_GPUMEM_CACHE_TO_GPU);
  if (error) {
    printf("KGSL circle failed: command cache clean errno=%d\n", error);
    goto done;
  }

  if (ioctl(kgsl_fd, IOCTL_KGSL_DRAWCTXT_CREATE, &context) < 0) {
    printf("KGSL circle failed: create context errno=%d\n", errno);
    goto done;
  }
  context_created = 1;

  struct kgsl_ibdesc ib = {
    .gpuaddr = command_buffer.alloc.gpuaddr,
    .sizedwords = command_count,
  };
  struct kgsl_ringbuffer_issueibcmds submit = {
    .drawctxt_id = context.drawctxt_id,
    .ibdesc_addr = (unsigned long)&ib,
    .numibs = 1,
    .flags = KGSL_CONTEXT_SUBMIT_IB_LIST,
  };
  if (ioctl(kgsl_fd, IOCTL_KGSL_RINGBUFFER_ISSUEIBCMDS, &submit) < 0) {
    printf("KGSL circle failed: submit command buffer errno=%d\n", errno);
    goto done;
  }
  printf("KGSL circle: submitted %u dwords, timestamp=%u\n",
         (unsigned int)command_count, submit.timestamp);

  struct kgsl_device_waittimestamp_ctxtid wait = {
    .context_id = context.drawctxt_id,
    .timestamp = submit.timestamp,
    .timeout = 5000,
  };
  if (ioctl(kgsl_fd, IOCTL_KGSL_DEVICE_WAITTIMESTAMP_CTXTID, &wait) < 0) {
    printf("KGSL circle failed: GPU wait errno=%d\n", errno);
    goto done;
  }
  error = gpu_memory_sync(kgsl_fd, &surface, KGSL_GPUMEM_CACHE_FROM_GPU);
  if (error) {
    printf("KGSL circle failed: surface cache invalidate errno=%d\n", error);
    goto done;
  }

  __sync_synchronize();
  memcpy((uint8_t *)fb_pixels + (size_t)mode.yoffset * fixed.line_length,
         (uint8_t *)surface.cpu + (size_t)mode.yoffset * fixed.line_length,
         (size_t)mode.yres * fixed.line_length);
  __sync_synchronize();
  printf("KGSL_CIRCLE_OK radius=%u thickness=%u framebuffer=%ux%u\n",
         radius, thickness, mode.xres, mode.yres);
  result = 0;

done:
  if (result != 0)
    printf("KGSL_CIRCLE_FAILED\n");
  if (context_created) {
    struct kgsl_drawctxt_destroy destroy = {
      .drawctxt_id = context.drawctxt_id,
    };
    ioctl(kgsl_fd, IOCTL_KGSL_DRAWCTXT_DESTROY, &destroy);
  }
  free(commands);
  gpu_memory_free(kgsl_fd, &command_buffer);
  gpu_memory_free(kgsl_fd, &surface);
  if (fb_pixels != MAP_FAILED) munmap(fb_pixels, fixed.smem_len);
  if (fb_fd >= 0) close(fb_fd);
  if (kgsl_fd >= 0) close(kgsl_fd);
  return result;
}

int kgsl_draw_circle_rgba(uint32_t *pixels, uint32_t width, uint32_t height,
                           uint32_t *written_pixels) {
  int result = EINVAL;
  int kgsl_fd = -1;
  struct gpu_memory surface = {0}, command_buffer = {0};
  struct kgsl_drawctxt_create context = {
    .flags = KGSL_CONTEXT_PREAMBLE | KGSL_CONTEXT_NO_GMEM_ALLOC,
  };
  int context_created = 0;
  uint32_t *commands = NULL;

  if (written_pixels) *written_pixels = 0;
  if (!pixels || width < 24 || height < 24 || width > 640 || height > 480)
    return EINVAL;
  size_t surface_bytes = (size_t)width * height * sizeof(uint32_t);
  memset(pixels, 0, surface_bytes);

  kgsl_fd = open("/dev/kgsl-3d0", O_RDWR | O_CLOEXEC);
  if (kgsl_fd < 0) {
    result = errno;
    goto done;
  }

  uint32_t radius = width < height ? width / 5u : height / 5u;
  if (radius > 160u) radius = 160u;
  uint32_t thickness = CIRCLE_THICKNESS;
  if (thickness >= radius) thickness = radius / 3u;
  size_t dwords = circle_command_size(radius, thickness) + 1u;
  if (!dwords || dwords > 0x3fffu * (2u * radius + 1u)) {
    result = EINVAL;
    goto done;
  }

  result = gpu_memory_alloc(kgsl_fd, surface_bytes, &surface);
  if (result) goto done;
  size_t command_bytes = dwords * sizeof(uint32_t);
  result = gpu_memory_alloc(kgsl_fd, command_bytes, &command_buffer);
  if (result) goto done;
  commands = (uint32_t *)malloc(command_bytes);
  if (!commands) {
    result = ENOMEM;
    goto done;
  }

  memset(surface.cpu, 0, surface_bytes);
  size_t command_count = build_circle_commands(
      commands, width, height, width * sizeof(uint32_t), 0, 0,
      surface.alloc.gpuaddr, 0xffffff00u, radius, thickness);
  commands[command_count++] = type7_packet(0x12u, 0); /* CP_WAIT_MEM_WRITES */
  if (command_count != dwords) {
    result = EINVAL;
    goto done;
  }
  memcpy(command_buffer.cpu, commands, command_count * sizeof(uint32_t));

  result = gpu_memory_sync(kgsl_fd, &surface, KGSL_GPUMEM_CACHE_TO_GPU);
  if (result) goto done;
  result = gpu_memory_sync(kgsl_fd, &command_buffer, KGSL_GPUMEM_CACHE_TO_GPU);
  if (result) goto done;

  if (ioctl(kgsl_fd, IOCTL_KGSL_DRAWCTXT_CREATE, &context) < 0) {
    result = errno;
    goto done;
  }
  context_created = 1;

  struct kgsl_ibdesc ib = {
    .gpuaddr = command_buffer.alloc.gpuaddr,
    .sizedwords = command_count,
  };
  struct kgsl_ringbuffer_issueibcmds submit = {
    .drawctxt_id = context.drawctxt_id,
    .ibdesc_addr = (unsigned long)&ib,
    .numibs = 1,
    .flags = KGSL_CONTEXT_SUBMIT_IB_LIST,
  };
  if (ioctl(kgsl_fd, IOCTL_KGSL_RINGBUFFER_ISSUEIBCMDS, &submit) < 0) {
    result = errno;
    goto done;
  }

  struct kgsl_device_waittimestamp_ctxtid wait = {
    .context_id = context.drawctxt_id,
    .timestamp = submit.timestamp,
    .timeout = 5000,
  };
  if (ioctl(kgsl_fd, IOCTL_KGSL_DEVICE_WAITTIMESTAMP_CTXTID, &wait) < 0) {
    result = errno;
    goto done;
  }
  result = gpu_memory_sync(kgsl_fd, &surface, KGSL_GPUMEM_CACHE_FROM_GPU);
  if (result) goto done;

  __sync_synchronize();
  memcpy(pixels, surface.cpu, surface_bytes);
  __sync_synchronize();
  if (written_pixels) {
    uint32_t count = 0;
    for (size_t i = 0; i < (size_t)width * height; i++)
      if (pixels[i] == 0xffffff00u) count++;
    *written_pixels = count;
    if (!count) {
      result = EIO;
      goto done;
    }
  }
  result = 0;

done:
  if (context_created) {
    struct kgsl_drawctxt_destroy destroy = {
      .drawctxt_id = context.drawctxt_id,
    };
    ioctl(kgsl_fd, IOCTL_KGSL_DRAWCTXT_DESTROY, &destroy);
  }
  free(commands);
  gpu_memory_free(kgsl_fd, &command_buffer);
  gpu_memory_free(kgsl_fd, &surface);
  if (kgsl_fd >= 0) close(kgsl_fd);
  return result;
}

int kgsl_circle_main(void) {
  FILE *report = fopen("/tmp/kgsl-circle-result.txt", "w");
  int result = kgsl_draw_circle();
  if (report) {
    fprintf(report, "%s\n", result == 0 ? "KGSL_CIRCLE_OK" : "KGSL_CIRCLE_FAILED");
    fclose(report);
  }
  return result;
}
