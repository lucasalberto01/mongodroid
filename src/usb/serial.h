#ifndef HELLO_USB_SERIAL_H
#define HELLO_USB_SERIAL_H

#include <pthread.h>
#include <stddef.h>

extern pthread_mutex_t ui_upload_lock;
extern char *ui_upload;
extern size_t ui_upload_size;

void *usb_start(void *unused);

#endif
