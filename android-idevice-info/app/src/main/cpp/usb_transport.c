#include "usb_transport.h"

#include <errno.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/usbdevice_fs.h>
#include <android/log.h>

#define LOG_TAG "idevice-usb"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define DEFAULT_TIMEOUT_MS 10000

int usb_transport_init(usb_transport_t *t, int fd, int bulk_in_ep, int bulk_out_ep)
{
    if (!t || fd < 0) return -1;

    t->fd = fd;
    t->bulk_in_ep = bulk_in_ep;
    t->bulk_out_ep = bulk_out_ep;
    t->timeout_ms = DEFAULT_TIMEOUT_MS;

    LOGI("USB transport init: fd=%d, in=0x%02x, out=0x%02x",
         fd, bulk_in_ep, bulk_out_ep);
    return 0;
}

int usb_transport_send(usb_transport_t *t, const void *data, int length)
{
    struct usbdevfs_bulktransfer bulk;
    memset(&bulk, 0, sizeof(bulk));
    bulk.ep = t->bulk_out_ep;
    bulk.len = length;
    bulk.timeout = t->timeout_ms;
    bulk.data = (void *)data;

    int ret = ioctl(t->fd, USBDEVFS_BULK, &bulk);
    if (ret < 0) {
        LOGE("USB send failed: ep=0x%02x len=%d errno=%d (%s)",
             t->bulk_out_ep, length, errno, strerror(errno));
        return -1;
    }
    return ret;
}

int usb_transport_recv(usb_transport_t *t, void *data, int length)
{
    struct usbdevfs_bulktransfer bulk;
    memset(&bulk, 0, sizeof(bulk));
    bulk.ep = t->bulk_in_ep;
    bulk.len = length;
    bulk.timeout = t->timeout_ms;
    bulk.data = data;

    int ret = ioctl(t->fd, USBDEVFS_BULK, &bulk);
    if (ret < 0) {
        LOGE("USB recv failed: ep=0x%02x len=%d errno=%d (%s)",
             t->bulk_in_ep, length, errno, strerror(errno));
        return -1;
    }
    return ret;
}
