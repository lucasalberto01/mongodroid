#ifndef HELLO_GRAPHICS_IMAGES_H
#define HELLO_GRAPHICS_IMAGES_H

#include "quickjs.h"

int image_decode_main(const char *argument);
JSValue js_gallery_list(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_image_draw(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
void bind_image_viewer(JSContext *ctx, JSValue global);

#endif
