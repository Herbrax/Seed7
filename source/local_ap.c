#include "local_ap.h"
#include "debuglog.h"

#include <switch.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#include "app.h"
#include "httpd.h"
#include "ldn_route.h"
#include "settings.h"
#include "switch_init.h"

#define AP_SSID_PREFIX  "Speed7"
#define AP_PASSPHRASE   "speed7ap"
#define AP_DNS_PORT         53
#define AP_DHCP_PORT        67
#define AP_DHCP_CLIENT_PORT 68
#define AP_HTTP_PORT        80
#define AP_DNS_TTL_SEC  15
#define AP_MAX_HTTP     4
#define AP_MAX_CLIENTS  8

#define HTTP_NINTENDO_HDR \
    "HTTP/1.1 200 OK\r\n" \
    "Content-Type: text/plain\r\n" \
    "Content-Length: 2\r\n" \
    "X-Organization: Nintendo\r\n" \
    "Cache-Control: max-age=0, no-cache, no-store\r\n" \
    "Pragma: no-cache\r\n" \
    "Connection: close\r\n" \
    "\r\n"

static const char   kNintendoOk[]    = HTTP_NINTENDO_HDR "ok";
static const size_t kNintendoHdrLen  = sizeof(HTTP_NINTENDO_HDR) - 1;
static const size_t kNintendoOkLen   = sizeof(kNintendoOk) - 1;

typedef struct {
    int      fd;
    uint64_t started_ms;
    char     buf[1024];
    size_t   len;
} HttpSlot;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static bool g_thread_valid = false;
static _Atomic bool g_stop = false;
static _Atomic bool g_skip_httpd_restore = false;
static bool g_starting = false;
static bool g_active = false;

static char     g_ssid[40] = AP_SSID_PREFIX;
static char     g_ip_str[24] = "";
static char     g_status[192] = "Off";
static uint32_t g_ap_ip = 0;    /* network byte order */
static uint32_t g_ap_mask = 0;  /* network byte order */

static uint32_t g_clients[AP_MAX_CLIENTS];
static char     g_client_str[AP_MAX_CLIENTS][24];
static int      g_client_count = 0;

static int      g_channel = SEED7_DEFAULT_AP_CHANNEL;
static uint32_t g_dns_allowed = 0;
static uint32_t g_dns_blocked = 0;
static uint32_t g_http_hits = 0;
static bool     g_dhcp_active = false;
static uint32_t g_dhcp_leases = 0;
static int      g_empty_member_polls = 0;
static uint64_t g_last_client_activity = 0;

static uint64_t now_ms(void) {
    return armTicksToNs(armGetSystemTick()) / 1000000ull;
}

static void ap_log(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    dbg_log_run("AP: %s", buf);
}

static void set_status(const char *fmt, ...) {
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&g_lock);
    snprintf(g_status, sizeof(g_status), "%s", buf);
    pthread_mutex_unlock(&g_lock);
    ap_log("%s", buf);
}

static bool ends_with_ci(const char *str, const char *suffix) {
    size_t sl = strlen(str);
    size_t fl = strlen(suffix);
    if (sl < fl) return false;
    return strcasecmp(str + (sl - fl), suffix) == 0;
}

static bool contains_ci(const char *haystack, const char *needle) {
    size_t nl = strlen(needle);
    if (nl == 0) return true;
    for (const char *p = haystack; *p; p++) {
        if (strncasecmp(p, needle, nl) == 0) return true;
    }
    return false;
}

/* Standard-mode Switch 2 / Switch 1 connectivity-check allowlist from the .ino. */
static bool is_ctest_domain(const char *qname) {
    if (ends_with_ci(qname, ".nintendo.net") && contains_ci(qname, "ctest"))
        return true;
    if (ends_with_ci(qname, ".nintendowifi.net") && contains_ci(qname, "conntest"))
        return true;
    return false;
}

static void note_client_ip(uint32_t ip_nbo) {
    if (!ip_nbo) return;
    pthread_mutex_lock(&g_lock);
    if (ip_nbo == g_ap_ip) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    g_last_client_activity = now_ms();
    g_empty_member_polls = 0;
    for (int i = 0; i < g_client_count; i++) {
        if (g_clients[i] == ip_nbo) {
            pthread_mutex_unlock(&g_lock);
            return;
        }
    }
    if (g_client_count < AP_MAX_CLIENTS) {
        g_clients[g_client_count] = ip_nbo;
        struct in_addr a;
        a.s_addr = ip_nbo;
        inet_ntop(AF_INET, &a, g_client_str[g_client_count], sizeof(g_client_str[0]));
        ap_log("client seen %s", g_client_str[g_client_count]);
        g_client_count++;
    }
    pthread_mutex_unlock(&g_lock);
}

static void refresh_members(uint32_t ap_ip_nbo) {
    Lp2pNodeInfo members[8];
    s32 total = 0;
    if (R_FAILED(lp2pGetMembers(members, 8, &total))) return;
    if (total > 8) total = 8;
    int remote = 0;
    for (s32 i = 0; i < total; i++) {
        struct sockaddr_in sin;
        memcpy(&sin, members[i].ip_addr, sizeof(sin));
        if (sin.sin_family == AF_INET && sin.sin_addr.s_addr != 0) {
            if (sin.sin_addr.s_addr == ap_ip_nbo) continue;
            remote++;
            note_client_ip(sin.sin_addr.s_addr);
        } else {
            remote++;
        }
    }
    if (remote > 0) {
        g_empty_member_polls = 0;
    } else {
        g_empty_member_polls++;
        if (g_empty_member_polls >= 3 && (now_ms() - g_last_client_activity >= 3000)) {
            pthread_mutex_lock(&g_lock);
            bool dropped = (g_client_count > 0);
            g_client_count = 0;
            pthread_mutex_unlock(&g_lock);
            if (dropped) ap_log("client disconnected");
        }
    }
}

static int open_udp_listener(uint32_t bind_ip, uint16_t port) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = bind_ip;
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        sa.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
            close(fd);
            return -1;
        }
    }
    return fd;
}

static int open_dhcp_listener(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(AP_DHCP_PORT);
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void handle_dhcp_burst(int dhcp_fd, uint32_t ap_ip_nbo, uint32_t ap_mask_nbo) {
    uint8_t pkt[576];
    for (int burst = 0; burst < 4; burst++) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        ssize_t n = recvfrom(dhcp_fd, pkt, sizeof(pkt), 0, (struct sockaddr *)&from, &fl);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            continue;
        }
        if (n < 240) continue;
        /* BOOTREQUEST, Ethernet, 6-byte MAC, DHCP magic cookie */
        if (pkt[0] != 1 || pkt[1] != 1 || pkt[2] != 6) continue;
        if (pkt[236] != 99 || pkt[237] != 130 || pkt[238] != 83 || pkt[239] != 99) continue;

        uint8_t msg_type = 0;
        uint32_t req_ip_nbo = 0;
        bool has_req_ip = false;
        size_t pos = 240;
        while (pos < (size_t)n) {
            uint8_t opt = pkt[pos++];
            if (opt == 0) continue;
            if (opt == 255) break;
            if (pos >= (size_t)n) break;
            uint8_t olen = pkt[pos++];
            if (pos + olen > (size_t)n) break;
            if (opt == 53 && olen >= 1) msg_type = pkt[pos];
            else if (opt == 50 && olen == 4) { memcpy(&req_ip_nbo, pkt + pos, 4); has_req_ip = true; }
            pos += olen;
        }

        uint32_t ciaddr_nbo = 0;
        memcpy(&ciaddr_nbo, pkt + 12, 4);
        uint32_t ap_h = ntohl(ap_ip_nbo);
        uint32_t offer_h = ((ap_h & 0xFFu) < 254u) ? (ap_h + 1u) : ((ap_h & 0xFFFFFF00u) | 2u);
        uint32_t offer_nbo = htonl(offer_h);
        uint32_t lease_nbo = htonl(3600u);
        uint32_t t1_nbo = htonl(1800u);
        uint32_t t2_nbo = htonl(3150u);
        uint32_t bcast = (ap_ip_nbo & ap_mask_nbo) | ~ap_mask_nbo;

        uint8_t reply_type = 0;
        if (msg_type == 1) {
            reply_type = 2; /* DHCPOFFER */
        } else if (msg_type == 3) {
            uint32_t want_ip = has_req_ip ? req_ip_nbo : ciaddr_nbo;
            if (want_ip != 0 && want_ip != offer_nbo) {
                uint32_t want_net = want_ip & ap_mask_nbo;
                uint32_t ap_net = ap_ip_nbo & ap_mask_nbo;
                if (want_net == ap_net && want_ip != ap_ip_nbo && want_ip != ap_net && want_ip != bcast) {
                    offer_nbo = want_ip;
                    reply_type = 5; /* DHCPACK on same subnet */
                } else {
                    reply_type = 6; /* DHCPNAK so client restarts DISCOVER cleanly */
                }
            } else {
                reply_type = 5; /* DHCPACK */
            }
        } else {
            continue;
        }

        uint8_t rep[320];
        memset(rep, 0, sizeof(rep));
        rep[0] = 2; /* BOOTREPLY */
        rep[1] = 1;
        rep[2] = 6;
        memcpy(rep + 4, pkt + 4, 4);     /* xid */
        rep[10] = (reply_type == 6) ? 0x80 : (uint8_t)(pkt[10] | (ciaddr_nbo == 0 ? 0x80 : 0x00));
        rep[11] = pkt[11];
        if (reply_type != 6) {
            if (ciaddr_nbo != 0 && reply_type == 5) memcpy(rep + 12, &ciaddr_nbo, 4);
            memcpy(rep + 16, &offer_nbo, 4); /* yiaddr */
            memcpy(rep + 20, &ap_ip_nbo, 4); /* siaddr */
        }
        memcpy(rep + 28, pkt + 28, 16);  /* chaddr */
        rep[236] = 99; rep[237] = 130; rep[238] = 83; rep[239] = 99;

        size_t o = 240;
        rep[o++] = 53; rep[o++] = 1; rep[o++] = reply_type;
        rep[o++] = 54; rep[o++] = 4; memcpy(rep + o, &ap_ip_nbo, 4); o += 4;
        if (reply_type != 6) {
            rep[o++] = 51; rep[o++] = 4; memcpy(rep + o, &lease_nbo, 4); o += 4;
            rep[o++] = 58; rep[o++] = 4; memcpy(rep + o, &t1_nbo, 4); o += 4;
            rep[o++] = 59; rep[o++] = 4; memcpy(rep + o, &t2_nbo, 4); o += 4;
            rep[o++] = 1;  rep[o++] = 4; memcpy(rep + o, &ap_mask_nbo, 4); o += 4;
            rep[o++] = 28; rep[o++] = 4; memcpy(rep + o, &bcast, 4); o += 4;
            rep[o++] = 3;  rep[o++] = 4; memcpy(rep + o, &ap_ip_nbo, 4); o += 4;
            rep[o++] = 6;  rep[o++] = 4; memcpy(rep + o, &ap_ip_nbo, 4); o += 4;
        }
        rep[o++] = 255;
        size_t send_len = (o < 300) ? 300 : o;

        struct sockaddr_in dst;
        memset(&dst, 0, sizeof(dst));
        dst.sin_family = AF_INET;
        dst.sin_port = htons(AP_DHCP_CLIENT_PORT);
        bool sent_ok = false;
        if (reply_type == 5 && ciaddr_nbo != 0 && (pkt[10] & 0x80) == 0) {
            dst.sin_addr.s_addr = ciaddr_nbo;
            sent_ok = (sendto(dhcp_fd, rep, send_len, 0, (struct sockaddr *)&dst, sizeof(dst)) >= 0);
        }
        if (!sent_ok) {
            dst.sin_addr.s_addr = bcast;
            sent_ok = (sendto(dhcp_fd, rep, send_len, 0, (struct sockaddr *)&dst, sizeof(dst)) >= 0);
        }
        if (!sent_ok) {
            dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
            sent_ok = (sendto(dhcp_fd, rep, send_len, 0, (struct sockaddr *)&dst, sizeof(dst)) >= 0);
        }
        if (!sent_ok && from.sin_addr.s_addr != 0) {
            dst.sin_addr.s_addr = from.sin_addr.s_addr;
            sendto(dhcp_fd, rep, send_len, 0, (struct sockaddr *)&dst, sizeof(dst));
        }

        char obuf[24] = "";
        struct in_addr oa; oa.s_addr = offer_nbo;
        inet_ntop(AF_INET, &oa, obuf, sizeof(obuf));
        ap_log("DHCP %s -> %s", reply_type == 2 ? "OFFER" : (reply_type == 5 ? "ACK" : "NAK"), obuf);
        if (reply_type == 5) {
            pthread_mutex_lock(&g_lock);
            g_dhcp_leases++;
            pthread_mutex_unlock(&g_lock);
            note_client_ip(offer_nbo);
        }
    }
}

static int open_tcp_listener(uint32_t bind_ip, uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = bind_ip;
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        sa.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
            close(fd);
            return -1;
        }
    }
    if (listen(fd, 4) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void handle_dns_burst(int dns_fd, uint32_t ap_ip_nbo) {
    uint8_t buf[512];
    for (int burst = 0; burst < 6; burst++) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        ssize_t n = recvfrom(dns_fd, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl);
        if (n <= 0) break;
        if (n < 12) continue;

        uint16_t qdcount = (uint16_t)(((uint16_t)buf[4] << 8) | buf[5]);
        if ((buf[2] & 0xF8) != 0 || qdcount == 0) continue;

        char qname[256];
        int qn_pos = 0;
        int pos = 12;
        bool found_root = false;
        while (pos < (int)n && (pos - 12) <= 255) {
            uint8_t label_len = buf[pos++];
            if (label_len == 0) { found_root = true; break; }
            if ((label_len & 0xC0) != 0) { found_root = false; break; }
            if (pos + label_len > (int)n) { found_root = false; break; }
            if (qn_pos > 0 && qn_pos < (int)sizeof(qname) - 1) qname[qn_pos++] = '.';
            for (uint8_t i = 0; i < label_len; i++) {
                char c = (char)buf[pos++];
                if (qn_pos < (int)sizeof(qname) - 1) qname[qn_pos++] = c;
            }
        }
        qname[qn_pos] = '\0';
        if (!found_root || pos + 4 > (int)n) continue;

        uint16_t qtype  = (uint16_t)(((uint16_t)buf[pos] << 8) | buf[pos + 1]);
        uint16_t qclass = (uint16_t)(((uint16_t)buf[pos + 2] << 8) | buf[pos + 3]);
        int q_end = pos + 4;

        bool allow = is_ctest_domain(qname);
        bool is_a  = (qtype == 1 || qtype == 255) && (qclass == 1 || qclass == 255);
        bool send_nx = !allow;
        bool send_a  = !send_nx && is_a && (q_end + 16 <= (int)sizeof(buf));

        uint8_t rd = buf[2] & 0x01;
        buf[2]  = (uint8_t)(0x84 | rd);
        buf[3]  = send_nx ? 0x83 : 0x80;
        buf[4]  = 0x00; buf[5]  = 0x01;
        buf[6]  = 0x00; buf[7]  = send_a ? 0x01 : 0x00;
        buf[8]  = 0x00; buf[9]  = 0x00;
        buf[10] = 0x00; buf[11] = 0x00;

        int resp_len = q_end;
        if (send_a) {
            uint8_t ans[16] = {
                0xC0, 0x0C,
                0x00, 0x01,
                0x00, 0x01,
                0x00, 0x00, 0x00, AP_DNS_TTL_SEC,
                0x00, 0x04,
                0, 0, 0, 0
            };
            memcpy(ans + 12, &ap_ip_nbo, 4);
            memcpy(buf + q_end, ans, 16);
            resp_len = q_end + 16;
        }

        sendto(dns_fd, buf, (size_t)resp_len, 0, (struct sockaddr *)&from, fl);
        note_client_ip(from.sin_addr.s_addr);

        pthread_mutex_lock(&g_lock);
        if (send_nx) g_dns_blocked++;
        else g_dns_allowed++;
        pthread_mutex_unlock(&g_lock);

        ap_log("DNS %s (T%u) -> %s", qname, (unsigned)qtype,
               send_a ? g_ip_str : (send_nx ? "NXDOMAIN" : "NOERROR(0)"));
    }
}

static void send_all_nb(int fd, const char *data, size_t len) {
    size_t sent = 0;
    uint64_t deadline = now_ms() + 300;
    while (sent < len && now_ms() < deadline) {
        ssize_t w = send(fd, data + sent, len - sent, 0);
        if (w > 0) { sent += (size_t)w; continue; }
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            svcSleepThread(5000000ull);
            continue;
        }
        break;
    }
}

static void close_http_slot(HttpSlot *s) {
    if (s->fd >= 0) {
        close(s->fd);
        s->fd = -1;
    }
    s->len = 0;
    s->started_ms = 0;
    s->buf[0] = '\0';
}

static void handle_http_slot(HttpSlot *s) {
    if (s->fd < 0) return;
    if (s->len + 1 < sizeof(s->buf)) {
        ssize_t r = recv(s->fd, s->buf + s->len, sizeof(s->buf) - 1 - s->len, 0);
        if (r > 0) {
            s->len += (size_t)r;
            s->buf[s->len] = '\0';
        } else if (r == 0) {
            close_http_slot(s);
            return;
        } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            close_http_slot(s);
            return;
        }
    }

    if (s->len == 0) return;
    if (strstr(s->buf, "\r\n\r\n") != NULL || strstr(s->buf, "\n\n") != NULL) {
        bool is_head = (strncasecmp(s->buf, "HEAD ", 5) == 0);
        send_all_nb(s->fd, kNintendoOk, is_head ? kNintendoHdrLen : kNintendoOkLen);
        shutdown(s->fd, SHUT_WR);
        close_http_slot(s);
        pthread_mutex_lock(&g_lock);
        g_http_hits++;
        pthread_mutex_unlock(&g_lock);
        ap_log("HTTP %s -> 200 Nintendo ok", is_head ? "HEAD" : "GET");
    }
}

static void *ap_worker(void *arg) {
    (void)arg;
    bool lp2p_inited = false;
    bool group_created = false;
    int dns_fd = -1;
    int http_fd = -1;
    int dhcp_fd = -1;
    HttpSlot slots[AP_MAX_HTTP];
    for (int i = 0; i < AP_MAX_HTTP; i++) {
        slots[i].fd = -1;
        slots[i].len = 0;
        slots[i].started_ms = 0;
    }

    set_status("Starting local AP...");
    bool wireless_on = true;
    Result wrc = nifmIsWirelessCommunicationEnabled(&wireless_on);
    if (R_SUCCEEDED(wrc) && !wireless_on) {
        set_status("Airplane Mode is on - enable Wi-Fi on Switch 1 first");
        goto cleanup;
    }

    ldn_route_stop();
    httpd_stop();

    bool using_sys = false;
    Result rc = lp2pInitialize(Lp2pServiceType_System);
    ap_log("AP: lp2pInitialize(System) rc=%08x", (unsigned)rc);
    if (R_SUCCEEDED(rc)) {
        using_sys = true;
    } else {
        rc = lp2pInitialize(Lp2pServiceType_App);
        ap_log("AP: lp2pInitialize(App) rc=%08x", (unsigned)rc);
    }
    if (R_FAILED(rc)) {
        set_status("AP init failed (%08x)", (unsigned)rc);
        goto cleanup;
    }
    lp2p_inited = true;

    Lp2pGroupInfo in_info;
    memset(&in_info, 0, sizeof(in_info));
    lp2pCreateGroupInfo(&in_info);

    s8 flags = 0;
    lp2pGroupInfoSetFlags(&in_info, &flags, 1);
    in_info.security_type = 3; /* Standard WPA2-PSK [11.0.0+] */
    if (using_sys) {
        /* Match Switch 1 Album Applet ("Send to Smartphone") lp2p:sys settings. */
        in_info.local_communication_id = 0x010000000000100DULL;
        in_info.priority = 55; /* SystemPriority */
        in_info.unk_x82 = 3;
        in_info.performance_requirement = 2;
        lp2pGroupInfoSetMemberCountMax(&in_info, 1);
    } else {
        in_info.priority = 90; /* ApplicationPriority */
        lp2pGroupInfoSetMemberCountMax(&in_info, 1);
    }
    int ch = settings_load_ap_channel();
    pthread_mutex_lock(&g_lock);
    g_channel = ch;
    pthread_mutex_unlock(&g_lock);
    lp2pGroupInfoSetFrequencyChannel(&in_info, 24, ch);
    lp2pGroupInfoSetServiceName(&in_info, AP_SSID_PREFIX);
    Result prc = lp2pGroupInfoSetPassphrase(&in_info, AP_PASSPHRASE);
    ap_log("AP: SetPassphrase rc=%08x", (unsigned)prc);
    if (R_FAILED(prc)) {
        set_status("AP passphrase setup failed (%08x)", (unsigned)prc);
        goto cleanup;
    }

    rc = lp2pCreateGroup(&in_info);
    ap_log("AP: lp2pCreateGroup(sys=%d, 2.4GHz ch%d) rc=%08x", (int)using_sys, ch, (unsigned)rc);
    if (R_FAILED(rc)) {
        lp2pGroupInfoSetFrequencyChannel(&in_info, 0, 0);
        rc = lp2pCreateGroup(&in_info);
        ap_log("AP: lp2pCreateGroup(sys=%d, default ch) rc=%08x", (int)using_sys, (unsigned)rc);
    }
    if (R_FAILED(rc) && using_sys) {
        /* Fallback: default security_type (0) lets flags=0 choose WPA2-PSK. */
        in_info.security_type = 0;
        rc = lp2pCreateGroup(&in_info);
        ap_log("AP: lp2pCreateGroup(sys=1, sec=0) rc=%08x", (unsigned)rc);
    }
    if (R_FAILED(rc)) {
        set_status("AP create failed (%08x)", (unsigned)rc);
        goto cleanup;
    }
    group_created = true;

    Lp2pGroupInfo actual;
    memset(&actual, 0, sizeof(actual));
    if (R_SUCCEEDED(lp2pGetGroupInfo(&actual)) && actual.service_name[0]) {
        pthread_mutex_lock(&g_lock);
        snprintf(g_ssid, sizeof(g_ssid), "%.32s", actual.service_name);
        pthread_mutex_unlock(&g_lock);
    }

    Lp2pIpConfig ip_cfg;
    memset(&ip_cfg, 0, sizeof(ip_cfg));
    rc = lp2pGetIpConfig(&ip_cfg);
    ap_log("AP: lp2pGetIpConfig rc=%08x", (unsigned)rc);
    if (R_FAILED(rc)) {
        set_status("AP IP config failed (%08x)", (unsigned)rc);
        goto cleanup;
    }

    struct sockaddr_in sin_ip, sin_mask;
    memcpy(&sin_ip, ip_cfg.ip_addr, sizeof(sin_ip));
    memcpy(&sin_mask, ip_cfg.subnet_mask, sizeof(sin_mask));
    uint32_t ap_ip = sin_ip.sin_addr.s_addr;
    uint32_t ap_mask = sin_mask.sin_addr.s_addr;
    if (!ap_mask) ap_mask = htonl(0xFFFFFF00u);

    char ip_buf[24] = "0.0.0.0";
    inet_ntop(AF_INET, &sin_ip.sin_addr, ip_buf, sizeof(ip_buf));

    pthread_mutex_lock(&g_lock);
    g_ap_ip = ap_ip;
    g_ap_mask = ap_mask;
    snprintf(g_ip_str, sizeof(g_ip_str), "%s", ip_buf);
    pthread_mutex_unlock(&g_lock);

    dns_fd = open_udp_listener(ap_ip, AP_DNS_PORT);
    http_fd = open_tcp_listener(ap_ip, AP_HTTP_PORT);
    dhcp_fd = open_dhcp_listener();
    ap_log("AP: ssid=%s ch=%d ip=%s dns_fd=%d http_fd=%d dhcp_fd=%d",
           g_ssid, ch, ip_buf, dns_fd, http_fd, dhcp_fd);

    if (dns_fd < 0 || http_fd < 0) {
        set_status("AP sockets failed (dns=%d http=%d errno=%d)", dns_fd, http_fd, errno);
        goto cleanup;
    }

    pthread_mutex_lock(&g_lock);
    g_active = true;
    g_starting = false;
    g_dhcp_active = (dhcp_fd >= 0);
    pthread_mutex_unlock(&g_lock);
    set_status("AP active: %s (ch %d, %s%s)", g_ssid, ch, ip_buf,
               dhcp_fd >= 0 ? ", DHCP on" : "");

    uint64_t last_member_poll = 0;
    while (!atomic_load(&g_stop)) {
        struct pollfd pfds[3 + AP_MAX_HTTP];
        int slot_map[3 + AP_MAX_HTTP];
        int nfds = 0;

        pfds[nfds].fd = dns_fd;
        pfds[nfds].events = POLLIN;
        pfds[nfds].revents = 0;
        slot_map[nfds++] = -1;

        pfds[nfds].fd = http_fd;
        pfds[nfds].events = POLLIN;
        pfds[nfds].revents = 0;
        slot_map[nfds++] = -2;

        if (dhcp_fd >= 0) {
            pfds[nfds].fd = dhcp_fd;
            pfds[nfds].events = POLLIN;
            pfds[nfds].revents = 0;
            slot_map[nfds++] = -3;
        }

        for (int i = 0; i < AP_MAX_HTTP; i++) {
            if (slots[i].fd >= 0) {
                pfds[nfds].fd = slots[i].fd;
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                slot_map[nfds++] = i;
            }
        }

        int pr = poll(pfds, (nfds_t)nfds, 100);
        uint64_t now = now_ms();

        if (pr > 0) {
            for (int k = 0; k < nfds; k++) {
                if (!pfds[k].revents) continue;
                int tag = slot_map[k];
                if (tag == -1) {
                    handle_dns_burst(dns_fd, ap_ip);
                } else if (tag == -3) {
                    handle_dhcp_burst(dhcp_fd, ap_ip, ap_mask);
                } else if (tag == -2) {
                    struct sockaddr_in cli;
                    socklen_t cl = sizeof(cli);
                    int cfd = accept(http_fd, (struct sockaddr *)&cli, &cl);
                    if (cfd >= 0) {
                        note_client_ip(cli.sin_addr.s_addr);
                        int fl = fcntl(cfd, F_GETFL, 0);
                        if (fl >= 0) fcntl(cfd, F_SETFL, fl | O_NONBLOCK);
                        int free_idx = -1;
                        for (int i = 0; i < AP_MAX_HTTP; i++) {
                            if (slots[i].fd < 0) { free_idx = i; break; }
                        }
                        if (free_idx >= 0) {
                            slots[free_idx].fd = cfd;
                            slots[free_idx].len = 0;
                            slots[free_idx].started_ms = now;
                        } else {
                            close(cfd);
                        }
                    }
                } else if (tag >= 0 && tag < AP_MAX_HTTP) {
                    handle_http_slot(&slots[tag]);
                }
            }
        }

        for (int i = 0; i < AP_MAX_HTTP; i++) {
            if (slots[i].fd >= 0 && now - slots[i].started_ms > 500) {
                close_http_slot(&slots[i]);
            }
        }

        pthread_mutex_lock(&g_lock);
        int cur_cc = g_client_count;
        pthread_mutex_unlock(&g_lock);
        uint64_t member_int = (cur_cc == 0) ? 500 : 1000;
        if (now - last_member_poll >= member_int) {
            last_member_poll = now;
            refresh_members(ap_ip);
        }
    }

cleanup:
    for (int i = 0; i < AP_MAX_HTTP; i++) close_http_slot(&slots[i]);
    if (dns_fd >= 0) close(dns_fd);
    if (http_fd >= 0) close(http_fd);
    if (dhcp_fd >= 0) close(dhcp_fd);
    if (group_created) {
        u32 tmp32 = 0;
        lp2pLeave(&tmp32);
        lp2pDestroyGroup();
    }
    if (lp2p_inited) lp2pExit();

    pthread_mutex_lock(&g_lock);
    g_active = false;
    g_starting = false;
    g_dhcp_active = false;
    g_ap_ip = 0;
    g_ap_mask = 0;
    g_ip_str[0] = '\0';
    g_client_count = 0;
    pthread_mutex_unlock(&g_lock);

    if (!atomic_load(&g_skip_httpd_restore)) {
        char net_ip[64];
        local_ip(net_ip, sizeof(net_ip));
        app_set_ip(net_ip);
        if (strcmp(net_ip, "unknown") != 0 && !httpd_running()) {
            httpd_start(settings_load_port());
        }
    }
    ap_log("stopped");
    return NULL;
}

bool local_ap_start(void) {
    pthread_mutex_lock(&g_lock);
    if (g_active || g_starting) {
        pthread_mutex_unlock(&g_lock);
        return true;
    }
    bool need_join = g_thread_valid;
    g_thread_valid = false;
    pthread_mutex_unlock(&g_lock);

    if (need_join) pthread_join(g_thread, NULL);

    pthread_mutex_lock(&g_lock);
    atomic_store(&g_stop, false);
    atomic_store(&g_skip_httpd_restore, false);
    g_starting = true;
    g_active = false;
    g_ap_ip = 0;
    g_ap_mask = 0;
    g_ip_str[0] = '\0';
    snprintf(g_ssid, sizeof(g_ssid), "%s", AP_SSID_PREFIX);
    g_client_count = 0;
    g_channel = settings_load_ap_channel();
    g_dns_allowed = 0;
    g_dns_blocked = 0;
    g_http_hits = 0;
    g_dhcp_active = false;
    g_dhcp_leases = 0;
    g_empty_member_polls = 0;
    g_last_client_activity = 0;
    snprintf(g_status, sizeof(g_status), "Starting local AP...");
    pthread_mutex_unlock(&g_lock);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    int rc = pthread_create(&g_thread, &attr, ap_worker, NULL);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        pthread_mutex_lock(&g_lock);
        g_starting = false;
        snprintf(g_status, sizeof(g_status), "Could not start AP thread");
        pthread_mutex_unlock(&g_lock);
        return false;
    }
    pthread_mutex_lock(&g_lock);
    g_thread_valid = true;
    pthread_mutex_unlock(&g_lock);
    return true;
}

static void local_ap_stop_impl(bool skip_restore) {
    pthread_mutex_lock(&g_lock);
    if (skip_restore) atomic_store(&g_skip_httpd_restore, true);
    atomic_store(&g_stop, true);
    bool need_join = g_thread_valid;
    g_thread_valid = false;
    pthread_mutex_unlock(&g_lock);

    if (need_join) pthread_join(g_thread, NULL);

    pthread_mutex_lock(&g_lock);
    g_active = false;
    g_starting = false;
    snprintf(g_status, sizeof(g_status), "Off");
    pthread_mutex_unlock(&g_lock);
}
void local_ap_stop(void) { local_ap_stop_impl(false); }
void local_ap_shutdown(void) { local_ap_stop_impl(true); }

bool local_ap_active(void) {
    pthread_mutex_lock(&g_lock);
    bool a = g_active;
    pthread_mutex_unlock(&g_lock);
    return a;
}

bool local_ap_starting(void) {
    pthread_mutex_lock(&g_lock);
    bool s = g_starting;
    pthread_mutex_unlock(&g_lock);
    return s;
}

const char *local_ap_ssid(void) {
    static char buf[40];
    pthread_mutex_lock(&g_lock);
    snprintf(buf, sizeof(buf), "%s", g_ssid);
    pthread_mutex_unlock(&g_lock);
    return buf;
}

const char *local_ap_pass(void) {
    return AP_PASSPHRASE;
}

const char *local_ap_ip_str(void) {
    static char buf[24];
    pthread_mutex_lock(&g_lock);
    snprintf(buf, sizeof(buf), "%s", g_ip_str);
    pthread_mutex_unlock(&g_lock);
    return buf;
}

const char *local_ap_status(void) {
    static char buf[192];
    pthread_mutex_lock(&g_lock);
    snprintf(buf, sizeof(buf), "%s", g_status);
    pthread_mutex_unlock(&g_lock);
    return buf;
}

bool local_ap_ip_mask(uint32_t *ip_out, uint32_t *mask_out) {
    pthread_mutex_lock(&g_lock);
    bool ok = g_active && g_ap_ip != 0;
    if (ok) {
        if (ip_out) *ip_out = g_ap_ip;
        if (mask_out) *mask_out = g_ap_mask ? g_ap_mask : htonl(0xFFFFFF00u);
    }
    pthread_mutex_unlock(&g_lock);
    return ok;
}

int local_ap_client_count(void) {
    pthread_mutex_lock(&g_lock);
    int n = g_client_count;
    pthread_mutex_unlock(&g_lock);
    return n;
}

bool local_ap_client_ip_at(int index, char *out, size_t outsz) {
    if (!out || outsz == 0) return false;
    out[0] = '\0';
    pthread_mutex_lock(&g_lock);
    bool ok = (index >= 0 && index < g_client_count && g_client_str[index][0] != '\0');
    if (ok) snprintf(out, outsz, "%s", g_client_str[index]);
    pthread_mutex_unlock(&g_lock);
    return ok;
}

uint32_t local_ap_dns_allowed(void) {
    pthread_mutex_lock(&g_lock);
    uint32_t v = g_dns_allowed;
    pthread_mutex_unlock(&g_lock);
    return v;
}

uint32_t local_ap_dns_blocked(void) {
    pthread_mutex_lock(&g_lock);
    uint32_t v = g_dns_blocked;
    pthread_mutex_unlock(&g_lock);
    return v;
}

uint32_t local_ap_http_hits(void) {
    pthread_mutex_lock(&g_lock);
    uint32_t v = g_http_hits;
    pthread_mutex_unlock(&g_lock);
    return v;
}

int local_ap_channel(void) {
    pthread_mutex_lock(&g_lock);
    int ch = g_channel;
    pthread_mutex_unlock(&g_lock);
    return ch;
}

bool local_ap_dhcp_active(void) {
    pthread_mutex_lock(&g_lock);
    bool a = g_dhcp_active;
    pthread_mutex_unlock(&g_lock);
    return a;
}

uint32_t local_ap_dhcp_leases(void) {
    pthread_mutex_lock(&g_lock);
    uint32_t n = g_dhcp_leases;
    pthread_mutex_unlock(&g_lock);
    return n;
}
