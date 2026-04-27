#include <jni.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <android/log.h>

#include "usb_transport.h"
#include "android_usbmuxd.h"

/*
 * If USE_LIBIMOBILEDEVICE is defined, we link against the cross-compiled
 * libimobiledevice and use its API. Otherwise, we use the built-in
 * direct lockdown implementation for zero-dependency MVP.
 */
#ifdef USE_LIBIMOBILEDEVICE
#include <libimobiledevice/libimobiledevice.h>
#include <libimobiledevice/lockdown.h>
#include <plist/plist.h>
#endif

#define LOG_TAG "idevice-jni"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/* --------------------------------------------------------------------------
 * Direct lockdown protocol (when not using libimobiledevice)
 *
 * The lockdown service on iPhone listens on port 62078.
 * Protocol: length-prefixed plist XML messages.
 *   - 4 bytes big-endian length
 *   - plist XML payload
 *
 * Initial handshake:
 *   1. Send QueryType -> receive "com.apple.mobile.lockdown"
 *   2. Send GetValue with Key -> receive Value
 *
 * Some values are available without pairing (e.g., DeviceName,
 * ProductType, ProductVersion). Others require a paired session.
 * -------------------------------------------------------------------------- */

/* Build a lockdown GetValue request plist */
static int build_getvalue_request(const char *key, char *buf, int buflen)
{
    if (key) {
        return snprintf(buf, buflen,
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
            "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
            "<plist version=\"1.0\">\n"
            "<dict>\n"
            "  <key>Key</key>\n"
            "  <string>%s</string>\n"
            "  <key>Label</key>\n"
            "  <string>iDeviceInfo</string>\n"
            "  <key>Request</key>\n"
            "  <string>GetValue</string>\n"
            "</dict>\n"
            "</plist>\n", key);
    }
    /* GetValue without key returns all public values */
    return snprintf(buf, buflen,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "  <key>Label</key>\n"
        "  <string>iDeviceInfo</string>\n"
        "  <key>Request</key>\n"
        "  <string>GetValue</string>\n"
        "</dict>\n"
        "</plist>\n");
}

static int build_query_type_request(char *buf, int buflen)
{
    return snprintf(buf, buflen,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "  <key>Label</key>\n"
        "  <string>iDeviceInfo</string>\n"
        "  <key>Request</key>\n"
        "  <string>QueryType</string>\n"
        "</dict>\n"
        "</plist>\n");
}

/* Extract string value from plist response */
static int extract_plist_value(const char *plist, const char *key,
                                char *value, int vallen)
{
    char search[256];
    snprintf(search, sizeof(search), "<key>%s</key>", key);
    const char *p = strstr(plist, search);
    if (!p) return -1;

    /* Check for <string> */
    const char *str = strstr(p + strlen(search), "<string>");
    const char *intg = strstr(p + strlen(search), "<integer>");
    const char *next_key = strstr(p + strlen(search), "<key>");

    if (str && (!next_key || str < next_key)) {
        str += 8;
        const char *end = strstr(str, "</string>");
        if (!end) return -1;
        int len = end - str;
        if (len >= vallen) len = vallen - 1;
        memcpy(value, str, len);
        value[len] = '\0';
        return 0;
    }

    if (intg && (!next_key || intg < next_key)) {
        intg += 9;
        const char *end = strstr(intg, "</integer>");
        if (!end) return -1;
        int len = end - intg;
        if (len >= vallen) len = vallen - 1;
        memcpy(value, intg, len);
        value[len] = '\0';
        return 0;
    }

    return -1;
}

/* Send a lockdown message (length-prefixed plist) over the usbmux TCP connection */
static int lockdown_send(usb_transport_t *transport, const char *plist, int plist_len)
{
    uint32_t net_len = htonl(plist_len);
    uint8_t *buf = (uint8_t *)malloc(4 + plist_len);
    if (!buf) return -1;
    memcpy(buf, &net_len, 4);
    memcpy(buf + 4, plist, plist_len);

    int ret = usb_tcp_send(transport, buf, 4 + plist_len);
    free(buf);
    return ret;
}

/* Receive a lockdown response */
static int lockdown_recv(usb_transport_t *transport, char *buf, int buflen)
{
    /* First read to get the length prefix + start of data */
    uint8_t tmp[65536];
    int total = 0;
    int n = usb_tcp_recv(transport, tmp, sizeof(tmp));
    if (n < 4) {
        LOGE("lockdown_recv: too short (%d)", n);
        return -1;
    }

    uint32_t msg_len = ntohl(*(uint32_t *)tmp);
    int payload_received = n - 4;

    if (payload_received > buflen - 1) payload_received = buflen - 1;
    memcpy(buf, tmp + 4, payload_received);
    total = payload_received;

    /* Read remaining chunks if needed */
    while (total < (int)msg_len && total < buflen - 1) {
        n = usb_tcp_recv(transport, tmp, sizeof(tmp));
        if (n <= 0) break;
        int copy = n;
        if (total + copy > buflen - 1) copy = buflen - 1 - total;
        memcpy(buf + total, tmp, copy);
        total += copy;
    }

    buf[total] = '\0';
    return total;
}

/* --------------------------------------------------------------------------
 * Direct device info retrieval (without libimobiledevice library)
 * -------------------------------------------------------------------------- */
static char *get_device_info_direct(usb_transport_t *transport)
{
    /* Connect to lockdown port (62078) */
    if (usb_tcp_connect(transport, 62078) < 0) {
        return strdup("{\"error\": \"Failed to connect to lockdown port 62078\"}");
    }
    LOGI("Connected to lockdown service");

    /* Send QueryType */
    char req[2048];
    int req_len = build_query_type_request(req, sizeof(req));
    if (lockdown_send(transport, req, req_len) < 0) {
        return strdup("{\"error\": \"Failed to send QueryType\"}");
    }

    char resp[65536];
    int resp_len = lockdown_recv(transport, resp, sizeof(resp));
    if (resp_len < 0) {
        return strdup("{\"error\": \"Failed to receive QueryType response\"}");
    }
    LOGI("QueryType response: %.200s...", resp);

    /* Now query all values (GetValue without key) */
    req_len = build_getvalue_request(NULL, req, sizeof(req));
    if (lockdown_send(transport, req, req_len) < 0) {
        return strdup("{\"error\": \"Failed to send GetValue\"}");
    }

    resp_len = lockdown_recv(transport, resp, sizeof(resp));
    if (resp_len < 0) {
        return strdup("{\"error\": \"Failed to receive GetValue response\"}");
    }
    LOGI("GetValue response length: %d", resp_len);

    /* Extract fields */
    char product_type[128] = "N/A";
    char product_version[128] = "N/A";
    char serial_number[128] = "N/A";
    char udid[128] = "N/A";
    char activation_state[128] = "N/A";
    char battery_cycles[128] = "N/A";
    char device_name[256] = "N/A";

    /* The response has a <key>Value</key><dict>...</dict> containing all values */
    const char *value_dict = strstr(resp, "<key>Value</key>");
    const char *search_buf = value_dict ? value_dict : resp;

    extract_plist_value(search_buf, "ProductType", product_type, sizeof(product_type));
    extract_plist_value(search_buf, "ProductVersion", product_version, sizeof(product_version));
    extract_plist_value(search_buf, "SerialNumber", serial_number, sizeof(serial_number));
    extract_plist_value(search_buf, "UniqueDeviceID", udid, sizeof(udid));
    extract_plist_value(search_buf, "ActivationState", activation_state, sizeof(activation_state));
    extract_plist_value(search_buf, "DeviceName", device_name, sizeof(device_name));

    /* BatteryCycleCount may not be in the default GetValue response */
    /* Try individual query */
    req_len = build_getvalue_request("BatteryCycleCount", req, sizeof(req));
    if (lockdown_send(transport, req, req_len) >= 0) {
        resp_len = lockdown_recv(transport, resp, sizeof(resp));
        if (resp_len > 0) {
            extract_plist_value(resp, "Value", battery_cycles, sizeof(battery_cycles));
        }
    }

    /* Build JSON result */
    char *json = (char *)malloc(2048);
    if (!json) return strdup("{\"error\": \"malloc failed\"}");

    snprintf(json, 2048,
        "{\n"
        "  \"DeviceName\": \"%s\",\n"
        "  \"ProductType\": \"%s\",\n"
        "  \"ProductVersion\": \"%s\",\n"
        "  \"SerialNumber\": \"%s\",\n"
        "  \"UniqueDeviceID\": \"%s\",\n"
        "  \"ActivationState\": \"%s\",\n"
        "  \"BatteryCycleCount\": \"%s\"\n"
        "}",
        device_name, product_type, product_version,
        serial_number, udid, activation_state, battery_cycles);

    return json;
}

/* --------------------------------------------------------------------------
 * libimobiledevice-based device info retrieval
 * -------------------------------------------------------------------------- */
#ifdef USE_LIBIMOBILEDEVICE
static char *get_device_info_libimobiledevice(void)
{
    idevice_t device = NULL;
    lockdownd_client_t lockdown = NULL;
    idevice_error_t dev_err;
    lockdownd_error_t lock_err;

    dev_err = idevice_new(&device, NULL);
    if (dev_err != IDEVICE_E_SUCCESS) {
        char err[256];
        snprintf(err, sizeof(err),
            "{\"error\": \"idevice_new failed: %d\"}", dev_err);
        return strdup(err);
    }

    lock_err = lockdownd_client_new(device, &lockdown, "iDeviceInfo");
    if (lock_err != LOCKDOWN_E_SUCCESS) {
        idevice_free(device);
        char err[256];
        snprintf(err, sizeof(err),
            "{\"error\": \"lockdownd_client_new failed: %d\"}", lock_err);
        return strdup(err);
    }

    /* Query device values */
    const char *keys[] = {
        "ProductType", "ProductVersion", "SerialNumber",
        "UniqueDeviceID", "ActivationState", "DeviceName",
        NULL
    };

    char values[7][256];
    memset(values, 0, sizeof(values));

    for (int i = 0; keys[i]; i++) {
        plist_t node = NULL;
        lock_err = lockdownd_get_value(lockdown, NULL, keys[i], &node);
        if (lock_err == LOCKDOWN_E_SUCCESS && node) {
            char *str = NULL;
            if (plist_get_node_type(node) == PLIST_STRING) {
                plist_get_string_val(node, &str);
                if (str) {
                    strncpy(values[i], str, 255);
                    free(str);
                }
            }
            plist_free(node);
        }
    }

    /* Try BatteryCycleCount (may need pairing) */
    char battery[256] = "N/A";
    {
        plist_t node = NULL;
        lock_err = lockdownd_get_value(lockdown,
            "com.apple.mobile.battery", "BatteryCycleCount", &node);
        if (lock_err == LOCKDOWN_E_SUCCESS && node) {
            uint64_t val = 0;
            if (plist_get_node_type(node) == PLIST_UINT) {
                plist_get_uint_val(node, &val);
                snprintf(battery, sizeof(battery), "%llu",
                    (unsigned long long)val);
            }
            plist_free(node);
        }
    }

    lockdownd_client_free(lockdown);
    idevice_free(device);

    char *json = (char *)malloc(2048);
    snprintf(json, 2048,
        "{\n"
        "  \"DeviceName\": \"%s\",\n"
        "  \"ProductType\": \"%s\",\n"
        "  \"ProductVersion\": \"%s\",\n"
        "  \"SerialNumber\": \"%s\",\n"
        "  \"UniqueDeviceID\": \"%s\",\n"
        "  \"ActivationState\": \"%s\",\n"
        "  \"BatteryCycleCount\": \"%s\"\n"
        "}",
        values[5], values[0], values[1],
        values[2], values[3], values[4], battery);

    return json;
}
#endif /* USE_LIBIMOBILEDEVICE */

/* --------------------------------------------------------------------------
 * JNI Entry Point
 * -------------------------------------------------------------------------- */

JNIEXPORT jstring JNICALL
Java_com_ideviceinfo_app_NativeBridge_getDeviceInfoJSON(
    JNIEnv *env, jobject thiz,
    jint usb_fd, jint bulk_in_ep, jint bulk_out_ep)
{
    LOGI("getDeviceInfoJSON: fd=%d in=0x%02x out=0x%02x",
         usb_fd, bulk_in_ep, bulk_out_ep);

    /* Initialize USB transport */
    usb_transport_t transport;
    if (usb_transport_init(&transport, usb_fd, bulk_in_ep, bulk_out_ep) < 0) {
        return (*env)->NewStringUTF(env,
            "{\"error\": \"USB transport init failed\"}");
    }

    /* USB-level version exchange with iPhone */
    if (usbmuxd_usb_handshake(&transport) < 0) {
        return (*env)->NewStringUTF(env,
            "{\"error\": \"USB handshake failed — check OTG connection\"}");
    }

    char *result = NULL;

#ifdef USE_LIBIMOBILEDEVICE
    /* Start usbmuxd proxy for libimobiledevice */
    int proxy_port = usbmuxd_proxy_start(&transport);
    if (proxy_port < 0) {
        return (*env)->NewStringUTF(env,
            "{\"error\": \"Failed to start usbmuxd proxy\"}");
    }

    /* Point libusbmuxd to our proxy */
    char addr[64];
    snprintf(addr, sizeof(addr), "127.0.0.1:%d", proxy_port);
    setenv("USBMUXD_SOCKET_ADDRESS", addr, 1);
    LOGI("Set USBMUXD_SOCKET_ADDRESS=%s", addr);

    /* Small delay to let proxy start accepting */
    usleep(100000);

    result = get_device_info_libimobiledevice();

    usbmuxd_proxy_stop();
#else
    /* Direct lockdown protocol — no external dependencies */
    result = get_device_info_direct(&transport);
#endif

    jstring jresult = (*env)->NewStringUTF(env,
        result ? result : "{\"error\": \"null result\"}");
    free(result);
    return jresult;
}
