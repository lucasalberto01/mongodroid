#ifndef HELLO_UI_CONTROLLER_H
#define HELLO_UI_CONTROLLER_H

#include "graphics/framebuffer.h"

void ui_run(int fb, struct fb_var_screeninfo *mode, unsigned char *pixels, u32 stride, u32 bytes);
int usb_apply_staged_ui(unsigned int timeout_ms);

#endif
