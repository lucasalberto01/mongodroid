#ifndef HELLO_NETWORK_WIFI_H
#define HELLO_NETWORK_WIFI_H

#include "quickjs.h"
#include <arpa/inet.h>
#include <stdatomic.h>

extern atomic_int wifi_status, connection_state;

void *wifi_start(void *unused);
int wlan_ipv4(char address[INET_ADDRSTRLEN]);
JSValue js_wifi_status(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_wifi_scan(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_wifi_results(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_wifi_connect(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_wifi_connection(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_wifi_control(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);
JSValue js_wifi_details(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
