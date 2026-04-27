#include "android_usbmuxd.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <android/log.h>

#define LOG_TAG "idevice-muxd"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

/* --------------------------------------------------------------------------
 * USB mux protocol structures (iPhone <-> host over USB)
 * -------------------------------------------------------------------------- */

/* USB mux header (all multi-byte fields are little-endian) */
struct usb_mux_header {
    uint32_t protocol;  /* 0=version, 6=tcp */
    uint32_t length;    /* total length including this header */
};

struct usb_version_packet {
    struct usb_mux_header hdr;
    uint32_t major;
    uint32_t minor;
    uint32_t padding;
};

/* TCP-over-USB header */
struct usb_tcp_header {
    struct usb_mux_header hdr;
    uint16_t sport;
    uint16_t dport;
    uint32_t seq;
    uint32_t ack;
    uint8_t  offset;    /* 0x50 = 5 words */
    uint8_t  flags;
    uint16_t window;
    uint16_t checksum;  /* always 0 */
    uint16_t urgent;    /* always 0 */
};

#define MUX_PROTO_VERSION 0
#define MUX_PROTO_TCP     6

#define TCP_SYN   0x02
#define TCP_ACK   0x10
#define TCP_RST   0x04
#define TCP_FIN   0x01

/* --------------------------------------------------------------------------
 * usbmuxd daemon protocol (libusbmuxd <-> proxy over socket)
 * -------------------------------------------------------------------------- */

struct usbmuxd_header {
    uint32_t length;    /* total length including this header */
    uint32_t version;   /* 0=binary, 1=plist */
    uint32_t type;      /* message type (for binary); 8=result for plist */
    uint32_t tag;       /* request/response tag */
};

#define USBMUXD_RESULT 1
#define USBMUXD_EVENT  8

/* --------------------------------------------------------------------------
 * Proxy state
 * -------------------------------------------------------------------------- */

static usb_transport_t *g_transport = NULL;
static int g_server_fd = -1;
static int g_proxy_port = -1;
static pthread_t g_proxy_thread;
static volatile int g_running = 0;

/* TCP sequence tracking for USB mux */
static uint32_t g_local_seq = 0;
static uint32_t g_remote_seq = 0;
static uint16_t g_local_port = 1;

/* --------------------------------------------------------------------------
 * Helpers
 * -------------------------------------------------------------------------- */

static int read_exact(int fd, void *buf, int len)
{
    int total = 0;
    while (total < len) {
        int n = read(fd, (char *)buf + total, len - total);
        if (n <= 0) return -1;
        total += n;
    }
    return total;
}

static int write_exact(int fd, const void *buf, int len)
{
    int total = 0;
    while (total < len) {
        int n = write(fd, (const char *)buf + total, len - total);
        if (n <= 0) return -1;
        total += n;
    }
    return total;
}

/* --------------------------------------------------------------------------
 * USB-level protocol
 * -------------------------------------------------------------------------- */

int usbmuxd_usb_handshake(usb_transport_t *transport)
{
    /* Send version packet */
    struct usb_version_packet pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.hdr.protocol = MUX_PROTO_VERSION;
    pkt.hdr.length = sizeof(pkt);
    pkt.major = 2;
    pkt.minor = 0;
    pkt.padding = 0;

    int ret = usb_transport_send(transport, &pkt, sizeof(pkt));
    if (ret < 0) {
        LOGE("Failed to send version packet");
        return -1;
    }
    LOGI("Sent version packet (%d bytes)", ret);

    /* Receive version response */
    struct usb_version_packet resp;
    memset(&resp, 0, sizeof(resp));
    ret = usb_transport_recv(transport, &resp, sizeof(resp));
    if (ret < 0) {
        LOGE("Failed to receive version response");
        return -1;
    }

    if (resp.hdr.protocol != MUX_PROTO_VERSION) {
        LOGE("Unexpected protocol in version response: %u", resp.hdr.protocol);
        return -1;
    }

    LOGI("Version exchange OK: device version %u.%u", resp.major, resp.minor);
    return 0;
}

/* Send a TCP SYN to a port on the device and wait for SYN-ACK */
int usb_tcp_connect(usb_transport_t *transport, uint16_t dport)
{
    g_local_seq = 1;
    g_remote_seq = 0;
    g_local_port++;

    /* SYN */
    struct usb_tcp_header syn;
    memset(&syn, 0, sizeof(syn));
    syn.hdr.protocol = MUX_PROTO_TCP;
    syn.hdr.length = sizeof(syn);
    syn.sport = htons(g_local_port);
    syn.dport = htons(dport);
    syn.seq = htonl(g_local_seq);
    syn.ack = 0;
    syn.offset = 0x50;
    syn.flags = TCP_SYN;
    syn.window = htons(131072 >> 8);

    int ret = usb_transport_send(transport, &syn, sizeof(syn));
    if (ret < 0) {
        LOGE("TCP SYN send failed");
        return -1;
    }
    LOGD("Sent TCP SYN to port %u", dport);

    /* Wait for SYN-ACK */
    uint8_t buf[4096];
    ret = usb_transport_recv(transport, buf, sizeof(buf));
    if (ret < (int)sizeof(struct usb_tcp_header)) {
        LOGE("TCP SYN-ACK recv failed (got %d bytes)", ret);
        return -1;
    }

    struct usb_tcp_header *synack = (struct usb_tcp_header *)buf;
    if (synack->hdr.protocol != MUX_PROTO_TCP) {
        LOGE("Expected TCP, got protocol %u", synack->hdr.protocol);
        return -1;
    }

    if ((synack->flags & (TCP_SYN | TCP_ACK)) != (TCP_SYN | TCP_ACK)) {
        if (synack->flags & TCP_RST) {
            LOGE("Connection refused (RST)");
            return -1;
        }
        LOGE("Unexpected TCP flags: 0x%02x", synack->flags);
        return -1;
    }

    g_remote_seq = ntohl(synack->seq) + 1;
    g_local_seq++;
    LOGD("Got SYN-ACK, remote_seq=%u", g_remote_seq);

    /* ACK */
    struct usb_tcp_header ack;
    memset(&ack, 0, sizeof(ack));
    ack.hdr.protocol = MUX_PROTO_TCP;
    ack.hdr.length = sizeof(ack);
    ack.sport = htons(g_local_port);
    ack.dport = htons(dport);
    ack.seq = htonl(g_local_seq);
    ack.ack = htonl(g_remote_seq);
    ack.offset = 0x50;
    ack.flags = TCP_ACK;
    ack.window = htons(131072 >> 8);

    ret = usb_transport_send(transport, &ack, sizeof(ack));
    if (ret < 0) {
        LOGE("TCP ACK send failed");
        return -1;
    }
    LOGD("TCP connected to port %u", dport);
    return 0;
}

/* Send data over established TCP connection */
int usb_tcp_send(usb_transport_t *transport, const void *data, int len)
{
    int total = sizeof(struct usb_tcp_header) + len;
    uint8_t *buf = (uint8_t *)malloc(total);
    if (!buf) return -1;

    struct usb_tcp_header *hdr = (struct usb_tcp_header *)buf;
    memset(hdr, 0, sizeof(*hdr));
    hdr->hdr.protocol = MUX_PROTO_TCP;
    hdr->hdr.length = total;
    hdr->sport = htons(g_local_port);
    hdr->dport = htons(62078); /* lockdown port */
    hdr->seq = htonl(g_local_seq);
    hdr->ack = htonl(g_remote_seq);
    hdr->offset = 0x50;
    hdr->flags = TCP_ACK;
    hdr->window = htons(131072 >> 8);

    memcpy(buf + sizeof(struct usb_tcp_header), data, len);

    int ret = usb_transport_send(transport, buf, total);
    free(buf);

    if (ret > 0) {
        g_local_seq += len;
    }
    return ret;
}

/* Receive data from TCP connection (strips TCP header) */
int usb_tcp_recv(usb_transport_t *transport, void *data, int maxlen)
{
    uint8_t buf[65536];
    int ret = usb_transport_recv(transport, buf, sizeof(buf));
    if (ret < (int)sizeof(struct usb_tcp_header)) {
        return -1;
    }

    struct usb_tcp_header *hdr = (struct usb_tcp_header *)buf;
    if (hdr->hdr.protocol != MUX_PROTO_TCP) {
        LOGE("Expected TCP protocol, got %u", hdr->hdr.protocol);
        return -1;
    }

    if (hdr->flags & TCP_RST) {
        LOGE("Connection reset by device");
        return -1;
    }

    int payload_len = ret - sizeof(struct usb_tcp_header);
    if (payload_len <= 0) {
        /* ACK-only packet */
        g_remote_seq = ntohl(hdr->seq);
        return 0;
    }

    if (payload_len > maxlen) {
        payload_len = maxlen;
    }

    memcpy(data, buf + sizeof(struct usb_tcp_header), payload_len);
    g_remote_seq = ntohl(hdr->seq) + payload_len;

    /* Send ACK */
    struct usb_tcp_header ack;
    memset(&ack, 0, sizeof(ack));
    ack.hdr.protocol = MUX_PROTO_TCP;
    ack.hdr.length = sizeof(ack);
    ack.sport = htons(g_local_port);
    ack.dport = htons(62078);
    ack.seq = htonl(g_local_seq);
    ack.ack = htonl(g_remote_seq);
    ack.offset = 0x50;
    ack.flags = TCP_ACK;
    ack.window = htons(131072 >> 8);
    usb_transport_send(transport, &ack, sizeof(ack));

    return payload_len;
}

/* --------------------------------------------------------------------------
 * Plist helpers (minimal — builds XML by hand for simplicity)
 * -------------------------------------------------------------------------- */

static const char *PLIST_HEADER =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
    "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
    "<plist version=\"1.0\">\n";
static const char *PLIST_FOOTER = "</plist>\n";

static int build_device_list_response(uint32_t tag, char *buf, int buflen)
{
    return snprintf(buf, buflen,
        "%s"
        "<dict>\n"
        "  <key>DeviceList</key>\n"
        "  <array>\n"
        "    <dict>\n"
        "      <key>DeviceID</key>\n"
        "      <integer>1</integer>\n"
        "      <key>MessageType</key>\n"
        "      <string>Attached</string>\n"
        "      <key>Properties</key>\n"
        "      <dict>\n"
        "        <key>ConnectionType</key>\n"
        "        <string>USB</string>\n"
        "        <key>DeviceID</key>\n"
        "        <integer>1</integer>\n"
        "        <key>SerialNumber</key>\n"
        "        <string>unknown</string>\n"
        "      </dict>\n"
        "    </dict>\n"
        "  </array>\n"
        "</dict>\n"
        "%s",
        PLIST_HEADER, PLIST_FOOTER);
}

static int build_result_response(uint32_t tag, int result_code, char *buf, int buflen)
{
    return snprintf(buf, buflen,
        "%s"
        "<dict>\n"
        "  <key>MessageType</key>\n"
        "  <string>Result</string>\n"
        "  <key>Number</key>\n"
        "  <integer>%d</integer>\n"
        "</dict>\n"
        "%s",
        PLIST_HEADER, result_code, PLIST_FOOTER);
}

static int build_buid_response(uint32_t tag, char *buf, int buflen)
{
    return snprintf(buf, buflen,
        "%s"
        "<dict>\n"
        "  <key>BUID</key>\n"
        "  <string>00000000-0000-0000-0000-000000000000</string>\n"
        "</dict>\n"
        "%s",
        PLIST_HEADER, PLIST_FOOTER);
}

static int build_pair_record_response(uint32_t tag, char *buf, int buflen)
{
    /* Return empty/not found for MVP — pairing not implemented */
    return snprintf(buf, buflen,
        "%s"
        "<dict>\n"
        "  <key>MessageType</key>\n"
        "  <string>Result</string>\n"
        "  <key>Number</key>\n"
        "  <integer>0</integer>\n"
        "</dict>\n"
        "%s",
        PLIST_HEADER, PLIST_FOOTER);
}

/* Extract a string value from a plist key (very basic parser) */
static int plist_extract_string(const char *plist, const char *key,
                                 char *value, int vallen)
{
    char search[256];
    snprintf(search, sizeof(search), "<key>%s</key>", key);
    const char *p = strstr(plist, search);
    if (!p) return -1;

    p = strstr(p, "<string>");
    if (!p) return -1;
    p += 8;

    const char *end = strstr(p, "</string>");
    if (!end) return -1;

    int len = end - p;
    if (len >= vallen) len = vallen - 1;
    memcpy(value, p, len);
    value[len] = '\0';
    return 0;
}

static int plist_extract_integer(const char *plist, const char *key)
{
    char search[256];
    snprintf(search, sizeof(search), "<key>%s</key>", key);
    const char *p = strstr(plist, search);
    if (!p) return -1;

    p = strstr(p, "<integer>");
    if (!p) return -1;
    p += 9;
    return atoi(p);
}

/* --------------------------------------------------------------------------
 * Proxy server: handles usbmuxd protocol from libusbmuxd
 * -------------------------------------------------------------------------- */

static void handle_client(int client_fd)
{
    LOGI("Proxy: client connected");

    while (g_running) {
        /* Read usbmuxd header */
        struct usbmuxd_header hdr;
        if (read_exact(client_fd, &hdr, sizeof(hdr)) < 0) {
            LOGD("Proxy: client disconnected");
            break;
        }

        uint32_t payload_len = hdr.length - sizeof(hdr);
        char *payload = NULL;
        if (payload_len > 0 && payload_len < 1048576) {
            payload = (char *)malloc(payload_len + 1);
            if (read_exact(client_fd, payload, payload_len) < 0) {
                free(payload);
                break;
            }
            payload[payload_len] = '\0';
        }

        LOGD("Proxy: msg version=%u type=%u tag=%u paylen=%u",
             hdr.version, hdr.type, hdr.tag, payload_len);

        char resp_payload[4096];
        int resp_len = 0;

        if (hdr.version == 1 && payload) {
            /* Plist protocol */
            char msg_type[64] = "";
            plist_extract_string(payload, "MessageType", msg_type, sizeof(msg_type));
            LOGD("Proxy: MessageType=%s", msg_type);

            if (strcmp(msg_type, "ListDevices") == 0) {
                resp_len = build_device_list_response(hdr.tag,
                    resp_payload, sizeof(resp_payload));
            } else if (strcmp(msg_type, "Connect") == 0) {
                int port = plist_extract_integer(payload, "PortNumber");
                /* iPhone port numbers are in network byte order in the plist */
                uint16_t real_port = (port >> 8) | ((port & 0xFF) << 8);
                LOGI("Proxy: Connect request to port %d (raw=%d)", real_port, port);

                int conn_ret = usb_tcp_connect(g_transport, real_port);
                resp_len = build_result_response(hdr.tag,
                    conn_ret == 0 ? 0 : 2, resp_payload, sizeof(resp_payload));

                if (conn_ret == 0) {
                    /* Send result first */
                    struct usbmuxd_header resp_hdr;
                    resp_hdr.length = sizeof(resp_hdr) + resp_len;
                    resp_hdr.version = 1;
                    resp_hdr.type = USBMUXD_RESULT;
                    resp_hdr.tag = hdr.tag;
                    write_exact(client_fd, &resp_hdr, sizeof(resp_hdr));
                    write_exact(client_fd, resp_payload, resp_len);

                    /* Now forward data bidirectionally */
                    LOGI("Proxy: entering data forwarding mode");
                    fd_set fds;
                    uint8_t fwd_buf[65536];

                    while (g_running) {
                        FD_ZERO(&fds);
                        FD_SET(client_fd, &fds);
                        struct timeval tv = { .tv_sec = 0, .tv_usec = 50000 };

                        int sel = select(client_fd + 1, &fds, NULL, NULL, &tv);

                        if (sel > 0 && FD_ISSET(client_fd, &fds)) {
                            /* Data from libusbmuxd -> iPhone */
                            int n = read(client_fd, fwd_buf, sizeof(fwd_buf));
                            if (n <= 0) break;
                            usb_tcp_send(g_transport, fwd_buf, n);
                        }

                        /* Data from iPhone -> libusbmuxd */
                        int n = usb_tcp_recv(g_transport, fwd_buf, sizeof(fwd_buf));
                        if (n > 0) {
                            if (write_exact(client_fd, fwd_buf, n) < 0) break;
                        } else if (n < 0) {
                            /* Check if it's a timeout or real error */
                            break;
                        }
                    }
                    LOGI("Proxy: data forwarding ended");
                    free(payload);
                    return;
                }
            } else if (strcmp(msg_type, "ReadBUID") == 0) {
                resp_len = build_buid_response(hdr.tag,
                    resp_payload, sizeof(resp_payload));
            } else if (strcmp(msg_type, "ReadPairRecord") == 0) {
                resp_len = build_pair_record_response(hdr.tag,
                    resp_payload, sizeof(resp_payload));
            } else if (strcmp(msg_type, "Listen") == 0) {
                /* Not needed for our use case, but respond OK */
                resp_len = build_result_response(hdr.tag, 0,
                    resp_payload, sizeof(resp_payload));
            } else {
                LOGI("Proxy: unhandled message type: %s", msg_type);
                resp_len = build_result_response(hdr.tag, 0,
                    resp_payload, sizeof(resp_payload));
            }
        }

        if (resp_len > 0) {
            struct usbmuxd_header resp_hdr;
            resp_hdr.length = sizeof(resp_hdr) + resp_len;
            resp_hdr.version = 1;
            resp_hdr.type = USBMUXD_RESULT;
            resp_hdr.tag = hdr.tag;
            write_exact(client_fd, &resp_hdr, sizeof(resp_hdr));
            write_exact(client_fd, resp_payload, resp_len);
        }

        free(payload);
    }
}

static void *proxy_thread_func(void *arg)
{
    (void)arg;
    LOGI("Proxy thread started on port %d", g_proxy_port);

    while (g_running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(g_server_fd,
            (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) {
            if (g_running) {
                LOGE("Proxy: accept failed: %s", strerror(errno));
            }
            continue;
        }
        handle_client(client_fd);
        close(client_fd);
    }

    LOGI("Proxy thread exiting");
    return NULL;
}

/* --------------------------------------------------------------------------
 * Public API
 * -------------------------------------------------------------------------- */

int usbmuxd_proxy_start(usb_transport_t *transport)
{
    g_transport = transport;

    g_server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (g_server_fd < 0) {
        LOGE("Cannot create proxy socket: %s", strerror(errno));
        return -1;
    }

    int opt = 1;
    setsockopt(g_server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0; /* let OS assign port */

    if (bind(g_server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        LOGE("Cannot bind proxy socket: %s", strerror(errno));
        close(g_server_fd);
        return -1;
    }

    if (listen(g_server_fd, 4) < 0) {
        LOGE("Cannot listen on proxy socket: %s", strerror(errno));
        close(g_server_fd);
        return -1;
    }

    socklen_t alen = sizeof(addr);
    getsockname(g_server_fd, (struct sockaddr *)&addr, &alen);
    g_proxy_port = ntohs(addr.sin_port);

    g_running = 1;
    if (pthread_create(&g_proxy_thread, NULL, proxy_thread_func, NULL) != 0) {
        LOGE("Cannot create proxy thread: %s", strerror(errno));
        close(g_server_fd);
        return -1;
    }

    LOGI("usbmuxd proxy started on port %d", g_proxy_port);
    return g_proxy_port;
}

void usbmuxd_proxy_stop(void)
{
    g_running = 0;
    if (g_server_fd >= 0) {
        shutdown(g_server_fd, SHUT_RDWR);
        close(g_server_fd);
        g_server_fd = -1;
    }
    pthread_join(g_proxy_thread, NULL);
    g_transport = NULL;
    LOGI("usbmuxd proxy stopped");
}
