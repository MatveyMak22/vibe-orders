#ifndef ANDROID_USBMUXD_H
#define ANDROID_USBMUXD_H

#include "usb_transport.h"
#include <stdint.h>

/*
 * In-process usbmuxd proxy for Android.
 *
 * This module starts a local TCP server that speaks the usbmuxd protocol.
 * libimobiledevice (via libusbmuxd) connects to this local server instead
 * of the system usbmuxd daemon. The proxy translates usbmux protocol
 * messages into USB bulk transfers to the connected iPhone.
 *
 * USB-level protocol (iPhone <-> host):
 *   - mux_header: { uint32 protocol, uint32 length }
 *   - protocol=0: version exchange
 *   - protocol=6: TCP data (with mini TCP header for SYN/ACK/data)
 *
 * Socket-level protocol (libusbmuxd <-> proxy):
 *   - usbmuxd_header: { uint32 length, uint32 version, uint32 type, uint32 tag }
 *   - version=1: plist-based messages (ListDevices, Connect, etc.)
 */

/**
 * Start the usbmuxd proxy in a background thread.
 * Returns the TCP port the proxy listens on, or -1 on error.
 * The caller should set USBMUXD_SOCKET_ADDRESS=127.0.0.1:<port>
 * before calling any libimobiledevice functions.
 */
int usbmuxd_proxy_start(usb_transport_t *transport);

/**
 * Stop the proxy and clean up resources.
 */
void usbmuxd_proxy_stop(void);

/**
 * Perform the USB-level version exchange with the iPhone.
 * Must be called after usb_transport_init and before proxy_start.
 * Returns 0 on success, -1 on failure.
 */
int usbmuxd_usb_handshake(usb_transport_t *transport);

/**
 * Establish a TCP connection to a port on the iPhone via USB mux.
 * Must be called after usbmuxd_usb_handshake.
 * Returns 0 on success, -1 on failure.
 */
int usb_tcp_connect(usb_transport_t *transport, uint16_t dport);

/**
 * Send data over an established USB mux TCP connection.
 * Returns bytes sent or -1 on error.
 */
int usb_tcp_send(usb_transport_t *transport, const void *data, int len);

/**
 * Receive data from an established USB mux TCP connection.
 * Returns bytes received, 0 for ACK-only, or -1 on error.
 */
int usb_tcp_recv(usb_transport_t *transport, void *data, int maxlen);

#endif /* ANDROID_USBMUXD_H */
