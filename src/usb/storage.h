#ifndef HELLO_USB_STORAGE_H
#define HELLO_USB_STORAGE_H

#include "quickjs.h"
#include <pthread.h>
#include <stdatomic.h>

#define STORAGE_MOUNTPOINT "/mnt/usb"
#define STORAGE_LINK STORAGE_USB_GADGET "/configs/c.1/mass_storage.usb0"
#define STORAGE_USB_CONFIG "/sys/kernel/config"
#define STORAGE_USB_GADGET STORAGE_USB_CONFIG "/usb_gadget/hello"

extern atomic_int storage_available, storage_failure, storage_errno;
extern pthread_mutex_t storage_lock;

int storage_gadget_setup(void);
int storage_set_mode(int enabled);
void storage_boot(void);
int storage_state_value(void);
int storage_phone_mount(void);
JSValue js_storage(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv);

#endif
