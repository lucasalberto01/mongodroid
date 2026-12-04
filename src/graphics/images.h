#ifndef HELLO_GRAPHICS_IMAGES_H
#define HELLO_GRAPHICS_IMAGES_H

#include "quickjs.h"
#include <stddef.h>

int image_decode_main(const char *argument);
int decode_app_icon_png(const unsigned char *encoded, size_t encoded_size, unsigned char *rgba, size_t rgba_capacity);
JSValue js_gallery_list(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_image_draw(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
void bind_image_viewer(JSContext *ctx, JSValue global);

#endif
