#ifndef HELLO_NETWORK_HTTP_H
#define HELLO_NETWORK_HTTP_H

#include "quickjs.h"

JSValue js_http_request(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_http_result(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_fetch_start(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_fetch_text(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
void fetch_abandon(JSContext *ctx);
void http_pump(JSContext *ctx);

#endif
