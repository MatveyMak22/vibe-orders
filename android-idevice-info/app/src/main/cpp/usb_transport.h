#ifndef USB_TRANSPORT_H
#define USB_TRANSPORT_H

#include <stdint.h>

typedef struct {
    int fd;           /* USB device file descriptor from Android */
    int bulk_in_ep;   /* Bulk IN endpoint address */
    int bulk_out_ep;  /* Bulk OUT endpoint address */
    int timeout_ms;   /* Timeout for USB operations */
} usb_transport_t;

/**
 * Initialize the USB transport with an Android USB file descriptor.
 */
int usb_transport_init(usb_transport_t *t, int fd, int bulk_in_ep, int bulk_out_ep);

/**
 * Send data via USB bulk OUT transfer.
 * Returns number of bytes sent, or -1 on error.
 */
int usb_transport_send(usb_transport_t *t, const void *data, int length);

/**
 * Receive data via USB bulk IN transfer.
 * Returns number of bytes received, or -1 on error.
 */
int usb_transport_recv(usb_transport_t *t, void *data, int length);

#endif /* USB_TRANSPORT_H */
