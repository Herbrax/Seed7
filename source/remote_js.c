/* remote_js.c - Remote JS Loader transport.
 *
 * Faithful port of civ-payload-sender (source/payload.c, source/net.c and the
 * send/recv loop in source/main.c) into the Seed7 UI.
 *
 * The only adaptation is the container: a `.Seed7` "CIV 7 Payload" file carries
 * the EXACT CIVPAY1 `.payload` bytes as base64 inside a ---PAYLOAD--- block, so
 * tools/mkseed7.py can wrap a real `.payload` and the app decodes it back to the
 * original bytes before running the CIVPAY1 parser:
 *
 *     <Title> - CIV 7 Payload - desc:"..."
 *     ---BEGIN---
 *     ---PAYLOAD---
 *     <base64 of the whole .payload file>
 *     ---END---
 *
 * Everything below (chunk parsing, {{ASSET:name[@start+len]}} substitution, TCP
 * connect/write, polled log read) mirrors the reference line for line. The
 * reference reads the container from a FILE*; here the same container lives in
 * memory, so fseek/fread become pointer arithmetic with identical semantics.
 */

#include "remote_js.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <switch.h>

#include "app.h"
#include "local_ap.h"
#include "seed7.h"
#include "settings.h"

#ifndef PATH_MAX
#define PATH_MAX 1024
#endif

/* ---- protocol constants (civ-payload-sender) ---- */
#define LOADER_PORT 9026
#define IDLE_TIMEOUT_S  180
#define TOTAL_TIMEOUT_S 3600
#define MSG_PAUSE_NS (100ULL * 1000ULL * 1000ULL)   /* 100 ms between messages */

#define MAX_CHUNK (512L * 1024 * 1024)
#define MAX_MSG   (64L * 1024 * 1024)

#define RJS_SCAN_MAX 12

/* ------------------------------------------------------------------------- */
/* UI state                                                                  */
/* ------------------------------------------------------------------------- */

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile RjsPhase g_phase = RJS_IDLE;
static volatile bool g_busy = false;
static volatile bool g_cancel = false;
static char g_status[192] = "Idle";
static char g_log[32768];
static size_t g_log_len = 0;

static char g_ip[64] = "";
static uint16_t g_port = LOADER_PORT;
static bool g_have_loader = false;

static char g_loader_ip[RJS_SCAN_MAX][24];
static volatile int g_loader_count = 0;
static volatile bool g_scanning = false;

static pthread_t g_thread;
static bool g_valid = false;

/* The socket the worker is currently blocked on (send path), so shutdown can
 * shutdown() it and wake a parked send()/recv(). Guarded by g_lock. */
static int g_active_fd = -1;

static void set_active_fd(int fd) {
    pthread_mutex_lock(&g_lock);
    g_active_fd = fd;
    pthread_mutex_unlock(&g_lock);
}

/* Unregister then close, so shutdown never touches a recycled descriptor. */
static void close_active_fd(int fd) {
    set_active_fd(-1);
    close(fd);
}

static uint64_t now_ms(void) {
    return armTicksToNs(armGetSystemTick()) / 1000000ull;
}

static void set_status_locked(RjsPhase ph, const char *fmt, ...) {
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    g_phase = ph;
    snprintf(g_status, sizeof(g_status), "%s", buf);
}

static void log_reset_locked(void) { g_log_len = 0; g_log[0] = '\0'; }

static void log_append_locked(const char *text, size_t n) {
    if (!text || n == 0) return;
    if (n >= sizeof(g_log) - 1) {
        text += n - (sizeof(g_log) - 1);
        n = sizeof(g_log) - 1;
        g_log_len = 0;
    } else if (g_log_len + n >= sizeof(g_log)) {
        size_t keep = (sizeof(g_log) - 1) / 2;
        if (keep > g_log_len) keep = g_log_len;
        memmove(g_log, g_log + g_log_len - keep, keep);
        g_log_len = keep;
    }
    memcpy(g_log + g_log_len, text, n);
    g_log_len += n;
    g_log[g_log_len] = '\0';
}

static bool rjs_cancelled(void) {
    pthread_mutex_lock(&g_lock);
    bool c = g_cancel;
    pthread_mutex_unlock(&g_lock);
    return c;
}

/* ------------------------------------------------------------------------- */
/* port of payload.h                                                         */
/* ------------------------------------------------------------------------- */

typedef struct {
    char *name;
    long off; /* offset of the base64 data within the container */
    long len; /* base64 data length */
} PayloadAsset;

typedef struct {
    long off; /* offset of the JS bytes */
    long len; /* JS byte length */
} PayloadMsg;

typedef struct {
    const unsigned char *data; /* the whole CIVPAY1 container */
    size_t size;
    char *name;
    uint32_t port;             /* 0 = use the configured port */
    PayloadAsset *assets;
    int asset_count;
    PayloadMsg *msgs;
    int msg_count;
} Payload;

/* ------------------------------------------------------------------------- */
/* port of payload.c                                                         */
/* ------------------------------------------------------------------------- */

static const char MAGIC[8] = { 'C', 'I', 'V', 'P', 'A', 'Y', '1', '\n' };

static uint32_t le32(const unsigned char *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

static uint16_t le16(const unsigned char *b) {
    return (uint16_t)(b[0] | (b[1] << 8));
}

static void set_err(char *err, size_t errlen, const char *msg) {
    if (err && errlen) snprintf(err, errlen, "%s", msg);
}

static void payload_close(Payload *p) {
    if (!p) return;
    free(p->name);
    free(p->assets);
    free(p->msgs);
    memset(p, 0, sizeof(*p));
}

/* payload_open() over a memory buffer. Same chunk walk as the reference. */
static int payload_open_mem(const unsigned char *blob, size_t fsize, Payload *p,
                            char *err, size_t errlen) {
    memset(p, 0, sizeof(*p));
    p->data = blob;
    p->size = fsize;

    if (fsize < 8 || memcmp(blob, MAGIC, 8) != 0) {
        set_err(err, errlen, "bad magic (not a CIVPAY1 container)");
        return -1;
    }

    int acap = 0, mcap = 0;
    size_t pos = 8;

    for (;;) {
        if (pos == fsize) break; /* clean EOF */
        if (pos + 8 > fsize) {
            set_err(err, errlen, "truncated chunk header");
            return -1;
        }
        char tag[5] = { (char)blob[pos], (char)blob[pos + 1], (char)blob[pos + 2],
                        (char)blob[pos + 3], 0 };
        uint32_t size = le32(blob + pos + 4);
        size_t here = pos + 8;

        if ((long)size < 0 || size > (uint32_t)MAX_CHUNK || here + size > fsize) {
            set_err(err, errlen, "chunk size out of range");
            return -1;
        }

        if (memcmp(tag, "END_", 4) == 0) break;

        if (memcmp(tag, "NAME", 4) == 0) {
            char *name = malloc((size_t)size + 1);
            if (!name) { set_err(err, errlen, "out of memory"); return -1; }
            memcpy(name, blob + here, size);
            name[size] = '\0';
            free(p->name);
            p->name = name;
        } else if (memcmp(tag, "PORT", 4) == 0) {
            if (size != 4) { set_err(err, errlen, "bad PORT chunk"); return -1; }
            p->port = le32(blob + here);
        } else if (memcmp(tag, "ASET", 4) == 0) {
            if (size < 2) { set_err(err, errlen, "ASET too small"); return -1; }
            uint16_t nlen = le16(blob + here);
            if ((uint32_t)nlen > size - 2) {
                set_err(err, errlen, "ASET name length out of range");
                return -1;
            }
            char *name = malloc((size_t)nlen + 1);
            if (!name) { set_err(err, errlen, "out of memory"); return -1; }
            memcpy(name, blob + here + 2, nlen);
            name[nlen] = '\0';

            PayloadAsset a;
            a.name = name;
            a.off = (long)(here + 2 + nlen);
            a.len = (long)size - 2 - (long)nlen;
            if (p->asset_count == acap) {
                int nc = acap ? acap * 2 : 8;
                PayloadAsset *na = realloc(p->assets, (size_t)nc * sizeof(*na));
                if (!na) { free(name); set_err(err, errlen, "out of memory (assets)"); return -1; }
                p->assets = na;
                acap = nc;
            }
            p->assets[p->asset_count++] = a;
        } else if (memcmp(tag, "MSGS", 4) == 0) {
            PayloadMsg m;
            m.off = (long)here;
            m.len = (long)size;
            if (p->msg_count == mcap) {
                int nc = mcap ? mcap * 2 : 8;
                PayloadMsg *nm = realloc(p->msgs, (size_t)nc * sizeof(*nm));
                if (!nm) { set_err(err, errlen, "out of memory (messages)"); return -1; }
                p->msgs = nm;
                mcap = nc;
            }
            p->msgs[p->msg_count++] = m;
        }
        /* unknown chunks: skip */
        pos = here + size;
    }

    if (p->msg_count == 0) {
        set_err(err, errlen, "container has no MSGS chunks");
        return -1;
    }
    return 0;
}

static const PayloadAsset *payload_find_asset(const Payload *p, const char *name,
                                              size_t nlen) {
    for (int i = 0; i < p->asset_count; i++) {
        const PayloadAsset *a = &p->assets[i];
        if (strlen(a->name) == nlen && memcmp(a->name, name, nlen) == 0) return a;
    }
    return NULL;
}

/* ------------------------------------------------------------------------- */
/* port of net.c                                                             */
/* ------------------------------------------------------------------------- */

static int parse_ipv4(const char *s, uint32_t *out) {
    uint32_t parts[4];
    int n = 0;
    const char *p = s;

    while (n < 4) {
        if (*p < '0' || *p > '9') return -1;
        uint32_t v = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            v = v * 10 + (uint32_t)(*p - '0');
            if (v > 255) return -1;
            p++;
            if (++digits > 3) return -1;
        }
        parts[n++] = v;
        if (n < 4) {
            if (*p != '.') return -1;
            p++;
        }
    }
    if (*p != '\0') return -1;
    *out = parts[0] | (parts[1] << 8) | (parts[2] << 16) | (parts[3] << 24);
    return 0;
}

/* net_connect_ipv4(): connect with an 8 s budget, polled in 250 ms slices so
 * exit/cancel never waits on a loader that vanished. The socket is switched
 * back to blocking (with SO_SNDTIMEO = 8 s) once connected. */
static int net_connect_ipv4(const char *ip, uint16_t port) {
    uint32_t addr;
    if (parse_ipv4(ip, &addr) != 0) return -2;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct timeval tv;
    tv.tv_sec = 8;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = (uint16_t)(((port >> 8) & 0xff) | ((port & 0xff) << 8));
    sa.sin_addr.s_addr = addr;

    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        if (errno != EINPROGRESS) { close(fd); return -3; }
        uint64_t deadline = now_ms() + 8000;
        for (;;) {
            if (rjs_cancelled() || now_ms() >= deadline) { close(fd); return -3; }
            struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
            int pr = poll(&pfd, 1, 250);
            if (pr < 0 && errno != EINTR) { close(fd); return -3; }
            if (pr > 0) {
                int soerr = 0;
                socklen_t el = sizeof(soerr);
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &el) != 0 || soerr != 0) {
                    close(fd);
                    return -3;
                }
                break;
            }
        }
    }
    fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    return fd;
}

/* net_write_all(): retry short writes and EAGAIN/EWOULDBLOCK (SO_SNDTIMEO
 * expiry), but give up as soon as we are cancelled -- otherwise a stalled
 * loader would spin here forever and remote_js_shutdown() would never join. */
static int net_write_all(int fd, const void *buf, size_t len) {
    const unsigned char *p = (const unsigned char *)buf;
    while (len > 0) {
        if (rjs_cancelled()) return -1;
        ssize_t n = send(fd, p, len, 0);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

/* stream_range(): stream a slice of a base64 asset to the socket. */
static int stream_range(int fd, Payload *p, const PayloadAsset *a, long off, long len) {
    if (off < 0) off = 0;
    if (len < 0 || off + len > a->len) len = a->len - off;
    if (len <= 0) return 0;

    const unsigned char *src = p->data + a->off + off;
    long left = len;
    while (left > 0) {
        size_t want = left > 65536 ? 65536 : (size_t)left;
        if (net_write_all(fd, src, want) != 0) return -1;
        src += want;
        left -= (long)want;
    }
    return 0;
}

/* payload_send_msg(): one MSGS body, expanding {{ASSET:name[@start+len]}}. */
static int payload_send_msg(int fd, Payload *p, const PayloadMsg *m, char *err,
                            size_t errlen) {
    if (m->len < 0 || m->len > MAX_MSG) {
        set_err(err, errlen, "message too large");
        return -1;
    }

    size_t len = (size_t)m->len;
    char *js = malloc(len + 1);
    if (!js) { set_err(err, errlen, "out of memory (message)"); return -1; }
    memcpy(js, p->data + m->off, len);
    js[len] = '\0';

    static const char TAG[] = "{{ASSET:";
    const size_t taglen = sizeof(TAG) - 1;

    size_t i = 0, start = 0;
    while (i + taglen <= len) {
        if (memcmp(js + i, TAG, taglen) == 0) {
            size_t j = i + taglen;
            while (j + 1 < len && !(js[j] == '}' && js[j + 1] == '}')) j++;
            if (j + 1 >= len) break; /* unterminated token: treat as literal */

            size_t tok = i + taglen;
            size_t nlen = j - tok;
            long slice_off = 0;
            long slice_len = -1;

            const char *at = memchr(js + tok, '@', nlen);
            if (at) {
                nlen = (size_t)(at - (js + tok));
                const char *q = at + 1;
                const char *end = js + j;

                long so = 0;
                int d = 0;
                while (q < end && *q >= '0' && *q <= '9') {
                    so = so * 10 + (*q - '0');
                    q++;
                    d++;
                }
                if (d == 0) {
                    snprintf(err, errlen, "bad @offset in asset token");
                    free(js);
                    return -2;
                }

                long sl = -1;
                if (q < end && *q == '+') {
                    q++;
                    sl = 0;
                    d = 0;
                    while (q < end && *q >= '0' && *q <= '9') {
                        sl = sl * 10 + (*q - '0');
                        q++;
                        d++;
                    }
                    if (d == 0) {
                        snprintf(err, errlen, "bad +length in asset token");
                        free(js);
                        return -2;
                    }
                }
                if (q != end) {
                    snprintf(err, errlen, "malformed asset token (name@start+len)");
                    free(js);
                    return -2;
                }
                slice_off = so;
                slice_len = sl;
            }

            const PayloadAsset *a = payload_find_asset(p, js + tok, nlen);
            if (!a) {
                int pn = nlen > 120 ? 120 : (int)nlen;
                snprintf(err, errlen, "missing asset '%.*s' referenced in message", pn,
                         js + tok);
                free(js);
                return -2;
            }

            if (i > start && net_write_all(fd, js + start, i - start) != 0) {
                free(js);
                set_err(err, errlen, "network write failed (literal)");
                return -3;
            }
            if (stream_range(fd, p, a, slice_off, slice_len) != 0) {
                free(js);
                set_err(err, errlen, "network/file error streaming asset");
                return -4;
            }

            i = j + 2;
            start = i;
        } else {
            i++;
        }
    }

    if (len > start && net_write_all(fd, js + start, len - start) != 0) {
        free(js);
        set_err(err, errlen, "network write failed (tail)");
        return -3;
    }

    free(js);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* .Seed7 ---PAYLOAD--- extraction + base64 decode                           */
/* ------------------------------------------------------------------------- */

static int b64_val(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static int b64_decode(const char *in, size_t n, unsigned char **out, size_t *outlen) {
    unsigned char *o = malloc(n / 4 * 3 + 8);
    if (!o) return -1;
    size_t oi = 0;
    int quad[4], qn = 0;
    for (size_t i = 0; i < n; i++) {
        int c = (unsigned char)in[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '=') break; /* padding */
        int v = b64_val(c);
        if (v < 0) { free(o); return -1; }
        quad[qn++] = v;
        if (qn == 4) {
            o[oi++] = (unsigned char)((quad[0] << 2) | (quad[1] >> 4));
            o[oi++] = (unsigned char)(((quad[1] & 15) << 4) | (quad[2] >> 2));
            o[oi++] = (unsigned char)(((quad[2] & 3) << 6) | quad[3]);
            qn = 0;
        }
    }
    if (qn == 2) {
        o[oi++] = (unsigned char)((quad[0] << 2) | (quad[1] >> 4));
    } else if (qn == 3) {
        o[oi++] = (unsigned char)((quad[0] << 2) | (quad[1] >> 4));
        o[oi++] = (unsigned char)(((quad[1] & 15) << 4) | (quad[2] >> 2));
    } else if (qn != 0) {
        free(o);
        return -1;
    }
    *out = o;
    *outlen = oi;
    return 0;
}

/* Read a .Seed7 file, decode its ---PAYLOAD--- base64 into a malloc'd buffer. */
static int seed7_read_payload(const char *path, unsigned char **blob, size_t *bloblen,
                              char *err, size_t errlen) {
    FILE *f = fopen(path, "rb");
    if (!f) { set_err(err, errlen, "cannot open file"); return -1; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); set_err(err, errlen, "seek failed"); return -1; }
    long sz = ftell(f);
    if (sz < 0 || (unsigned long)sz > SEED7_MAX_BYTES) {
        fclose(f); set_err(err, errlen, "file too large"); return -1;
    }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); set_err(err, errlen, "out of memory"); return -1; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); set_err(err, errlen, "short read"); return -1; }
    buf[sz] = '\0';

    static const char TAG[] = "---PAYLOAD---";
    char *tag = strstr(buf, TAG);
    if (!tag) { free(buf); set_err(err, errlen, "no ---PAYLOAD--- block"); return -1; }
    char *body = tag + (sizeof(TAG) - 1);
    char *end = strstr(body, "---END---");
    size_t blen = end ? (size_t)(end - body) : strlen(body);

    int rc = b64_decode(body, blen, blob, bloblen);
    free(buf);
    if (rc != 0) { set_err(err, errlen, "bad base64"); return -1; }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* recv_loop() - port of main.c's recv_loop                                  */
/* ------------------------------------------------------------------------- */

static void recv_loop(int fd, int idx, int total) {
    char buf[4096];
    uint64_t start = now_ms(), last = start;

    for (;;) {
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, 250);

        if (pr > 0) {
            ssize_t n = recv(fd, buf, sizeof(buf), 0);
            if (n > 0) {
                pthread_mutex_lock(&g_lock);
                log_append_locked(buf, (size_t)n);
                pthread_mutex_unlock(&g_lock);
                last = now_ms();
            } else if (n == 0) {
                break; /* peer closed */
            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                break;
            }
        } else if (pr < 0) {
            if (errno != EINTR) break;
        }

        if (rjs_cancelled()) break;

        uint64_t now = now_ms();
        if (now - last > (uint64_t)IDLE_TIMEOUT_S * 1000ULL) {
            pthread_mutex_lock(&g_lock);
            log_append_locked("[receive idle timeout]\n", 23);
            pthread_mutex_unlock(&g_lock);
            break;
        }
        if (now - start > (uint64_t)TOTAL_TIMEOUT_S * 1000ULL) {
            pthread_mutex_lock(&g_lock);
            log_append_locked("[receive total timeout]\n", 24);
            pthread_mutex_unlock(&g_lock);
            break;
        }

        pthread_mutex_lock(&g_lock);
        set_status_locked(RJS_SENDING, "Msg %d/%d: streaming log...", idx, total);
        pthread_mutex_unlock(&g_lock);
    }
}

/* ------------------------------------------------------------------------- */
/* send worker                                                               */
/* ------------------------------------------------------------------------- */

typedef struct { char path[PATH_MAX]; } SendArgs;

static bool has_js_suffix(const char *s) {
    size_t n = strlen(s);
    return n > 3 && strcasecmp(s + n - 3, ".js") == 0;
}

static void *send_worker(void *argp) {
    SendArgs *a = (SendArgs *)argp;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s", a->path);
    free(a);

    char err[192];
    pthread_mutex_lock(&g_lock);
    char ip[64];
    uint16_t port = g_port;
    snprintf(ip, sizeof(ip), "%s", g_ip);
    log_reset_locked();
    pthread_mutex_unlock(&g_lock);

    unsigned char *blob = NULL;
    size_t bloblen = 0;
    Payload p;
    bool need_free = false;

    if (has_js_suffix(path)) {
        /* A plain .js file is one raw MSGS with no assets. */
        FILE *f = fopen(path, "rb");
        if (!f) {
            pthread_mutex_lock(&g_lock);
            set_status_locked(RJS_ERROR, "Open failed: cannot open file");
            g_busy = false;
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        rewind(f);
        if (sz <= 0) {
            fclose(f);
            pthread_mutex_lock(&g_lock);
            set_status_locked(RJS_ERROR, "Open failed: empty file");
            g_busy = false;
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
        blob = malloc((size_t)sz);
        if (!blob || fread(blob, 1, (size_t)sz, f) != (size_t)sz) {
            fclose(f);
            free(blob);
            pthread_mutex_lock(&g_lock);
            set_status_locked(RJS_ERROR, "Open failed: read error");
            g_busy = false;
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
        fclose(f);
        bloblen = (size_t)sz;
        need_free = true;
        memset(&p, 0, sizeof(p));
        p.data = blob;
        p.size = bloblen;
        p.msgs = calloc(1, sizeof(PayloadMsg));
        if (!p.msgs) { free(blob); pthread_mutex_lock(&g_lock); set_status_locked(RJS_ERROR, "Out of memory"); g_busy = false; pthread_mutex_unlock(&g_lock); return NULL; }
        p.msgs[0].off = 0;
        p.msgs[0].len = (long)bloblen;
        p.msg_count = 1;
    } else {
        if (seed7_read_payload(path, &blob, &bloblen, err, sizeof(err)) != 0) {
            pthread_mutex_lock(&g_lock);
            set_status_locked(RJS_ERROR, "Open failed: %.150s", err);
            g_busy = false;
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
        need_free = true;
        if (payload_open_mem(blob, bloblen, &p, err, sizeof(err)) != 0) {
            free(blob);
            pthread_mutex_lock(&g_lock);
            set_status_locked(RJS_ERROR, "Open failed: %.150s", err);
            g_busy = false;
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
    }

    uint16_t use_port = p.port ? (uint16_t)p.port : port;
    int total = p.msg_count;
    int ok = 1;

    pthread_mutex_lock(&g_lock);
    set_status_locked(RJS_SENDING, "Sending %d message(s) to %s:%u", total, ip,
                      (unsigned)use_port);
    pthread_mutex_unlock(&g_lock);

    for (int k = 0; k < total; k++) {
        pthread_mutex_lock(&g_lock);
        set_status_locked(RJS_SENDING, "Msg %d/%d: connecting...", k + 1, total);
        pthread_mutex_unlock(&g_lock);

        int fd = net_connect_ipv4(ip, use_port);
        if (fd < 0) {
            pthread_mutex_lock(&g_lock);
            set_status_locked(RJS_ERROR, "Connect failed (%d); is loader up?", fd);
            g_busy = false;
            pthread_mutex_unlock(&g_lock);
            ok = 0;
            break;
        }
        set_active_fd(fd);

        pthread_mutex_lock(&g_lock);
        set_status_locked(RJS_SENDING, "Msg %d/%d: sending...", k + 1, total);
        pthread_mutex_unlock(&g_lock);

        int sr = payload_send_msg(fd, &p, &p.msgs[k], err, sizeof(err));
        if (sr != 0) {
            shutdown(fd, SHUT_WR);
            close_active_fd(fd);
            pthread_mutex_lock(&g_lock);
            set_status_locked(RJS_ERROR, "Send failed: %.150s", err);
            g_busy = false;
            pthread_mutex_unlock(&g_lock);
            ok = 0;
            break;
        }

        shutdown(fd, SHUT_WR);
        recv_loop(fd, k + 1, total);
        close_active_fd(fd);

        if (rjs_cancelled()) { ok = 0; break; }
        svcSleepThread(MSG_PAUSE_NS);
    }

    payload_close(&p);
    if (need_free) free(blob);

    if (ok) {
        pthread_mutex_lock(&g_lock);
        set_status_locked(RJS_DONE, "Done (%d message(s)).", total);
        g_busy = false;
        pthread_mutex_unlock(&g_lock);
    } else {
        pthread_mutex_lock(&g_lock);
        g_busy = false;
        pthread_mutex_unlock(&g_lock);
    }
    return NULL;
}

/* ------------------------------------------------------------------------- */
/* scan worker (Seed7 UI loader finder; not part of the reference sender)    */
/* ------------------------------------------------------------------------- */

static bool scan_local_ip_mask(u32 *ip, u32 *mask) {
    if (local_ap_ip_mask(ip, mask)) return true;
    u32 gw = 0, d1 = 0, d2 = 0;
    if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(ip, mask, &gw, &d1, &d2)) && *ip && *mask)
        return true;
    if (R_SUCCEEDED(nifmGetCurrentIpAddress(ip)) && *ip) {
        *mask = htonl(0xFFFFFF00u);
        return true;
    }
    u32 h = htonl((u32)gethostid());
    if (h && h != htonl(INADDR_LOOPBACK)) {
        *ip = h;
        *mask = htonl(0xFFFFFF00u);
        return true;
    }
    return false;
}

static void *scan_worker(void *argp) {
    (void)argp;
    u32 ip = 0, mask = 0;
    if (!scan_local_ip_mask(&ip, &mask)) {
        pthread_mutex_lock(&g_lock);
        set_status_locked(RJS_IDLE, "No Wi-Fi connection");
        g_scanning = false; g_busy = false;
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }
    u32 lh = ntohl(ip), mh = ntohl(mask);
    u64 cnt = (u64)(~mh) + 1;
    if (cnt < 4) {
        pthread_mutex_lock(&g_lock);
        set_status_locked(RJS_IDLE, "Unusual subnet size");
        g_scanning = false; g_busy = false;
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }
    if (cnt > 1024) { mh = 0xFFFFFF00u; cnt = 256; }
    u32 net = lh & mh;
    u32 cand[1024]; unsigned n = 0;
    if (local_ap_active()) {
        int cc = local_ap_client_count();
        for (int ci = 0; ci < cc && n < 1024; ci++) {
            struct in_addr ca;
            char cip[24];
            if (local_ap_client_ip_at(ci, cip, sizeof(cip)) && inet_pton(AF_INET, cip, &ca) == 1 && ca.s_addr != ip)
                cand[n++] = ca.s_addr;
        }
    }
    unsigned priority_n = n;
    if (!(local_ap_active() && priority_n > 0)) {
        for (u32 off = 1; off < cnt - 1 && n < 1024; off++) {
            u32 c = net + off;
            if (c == lh) continue;
            u32 cn = htonl(c);
            bool dup = false;
            for (unsigned k = 0; k < priority_n; k++) { if (cand[k] == cn) { dup = true; break; } }
            if (!dup) cand[n++] = cn;
        }
    }

    pthread_mutex_lock(&g_lock);
    g_loader_count = 0;
    pthread_mutex_unlock(&g_lock);

    u64 deadline = now_ms() + 20000;
    int pass = 0;
    struct in_addr self_a; self_a.s_addr = ip;
    while (now_ms() < deadline && g_loader_count == 0 && pass < 5 && !rjs_cancelled()) {
        pass++;
        pthread_mutex_lock(&g_lock);
        set_status_locked(RJS_SCANNING, "Scanning %s (pass %d)...", inet_ntoa(self_a), pass);
        pthread_mutex_unlock(&g_lock);

        for (unsigned base = 0; base < n && g_loader_count == 0 && !rjs_cancelled(); base += 8) {
            struct pollfd pfds[8];
            int idx[8];
            int nfds = 0;
            unsigned batch = n - base; if (batch > 8) batch = 8;

            for (unsigned i = 0; i < batch; i++) {
                int fd = socket(AF_INET, SOCK_STREAM, 0);
                if (fd < 0) continue;
                int fl = fcntl(fd, F_GETFL, 0);
                fcntl(fd, F_SETFL, fl | O_NONBLOCK);
                struct sockaddr_in sa;
                memset(&sa, 0, sizeof(sa));
                sa.sin_family = AF_INET;
                sa.sin_port = htons(LOADER_PORT);
                sa.sin_addr.s_addr = cand[base + i];
                int rc = connect(fd, (struct sockaddr *)&sa, sizeof(sa));
                if (rc < 0 && errno != EINPROGRESS) { close(fd); continue; }
                pfds[nfds].fd = fd;
                pfds[nfds].events = POLLOUT;
                pfds[nfds].revents = 0;
                idx[nfds] = (int)i;
                nfds++;
            }

            /* 800 ms total, in 200 ms slices so cancel is noticed quickly. */
            for (int w = 0; w < 4 && nfds > 0 && !rjs_cancelled(); w++) {
                if (poll(pfds, (nfds_t)nfds, 200) != 0) break;
            }

            for (int k = 0; k < nfds; k++) {
                int fd = pfds[k].fd;
                bool found = false;
                if (pfds[k].revents & (POLLOUT | POLLERR | POLLHUP)) {
                    int err = 0; socklen_t el = sizeof(err);
                    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0)
                        found = true;
                }
                if (found) {
                    pthread_mutex_lock(&g_lock);
                    if (g_loader_count < RJS_SCAN_MAX) {
                        struct in_addr aa; aa.s_addr = cand[base + (unsigned)idx[k]];
                        snprintf(g_loader_ip[g_loader_count], sizeof(g_loader_ip[0]), "%s", inet_ntoa(aa));
                        g_loader_count++;
                    }
                    pthread_mutex_unlock(&g_lock);
                }
                close(fd);
            }
        }
        if (g_loader_count == 0 && !rjs_cancelled()) svcSleepThread(200ull * 1000ull * 1000ull);
    }

    pthread_mutex_lock(&g_lock);
    set_status_locked(RJS_FOUND, g_loader_count ? "Found %d loader(s)" : "No loader found", g_loader_count);
    g_scanning = false;
    g_busy = false;
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

static bool spawn_thread(void *(*fn)(void *), void *arg) {
    if (g_valid) { pthread_join(g_thread, NULL); g_valid = false; }
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    int rc = pthread_create(&th, &at, fn, arg);
    pthread_attr_destroy(&at);
    if (rc == 0) { g_thread = th; g_valid = true; return true; }
    free(arg);
    return false;
}

/* ------------------------------------------------------------------------- */
/* public API                                                                */
/* ------------------------------------------------------------------------- */

void remote_js_init(void) {
    pthread_mutex_lock(&g_lock);
    g_phase = RJS_IDLE;
    g_busy = false;
    g_cancel = false;
    g_have_loader = false;
    g_scanning = false;
    g_loader_count = 0;
    g_ip[0] = '\0';
    g_port = LOADER_PORT;
    snprintf(g_status, sizeof(g_status), "Search for the loader");
    log_reset_locked();
    pthread_mutex_unlock(&g_lock);
}

void remote_js_shutdown(void) {
    /* Must leave no thread inside a BSD call: socketExit() in userAppExit runs
     * right after, and hbloader reuses this process for the next launch. Set
     * cancel and shutdown() the live socket so a parked send()/recv() returns;
     * every wait in the workers is now sliced (<=250 ms) and checks cancel, so
     * the join below is bounded. */
    pthread_mutex_lock(&g_lock);
    g_cancel = true;
    if (g_active_fd >= 0) shutdown(g_active_fd, SHUT_RDWR);
    pthread_mutex_unlock(&g_lock);
    if (g_valid) { pthread_join(g_thread, NULL); g_valid = false; }
}

void remote_js_scan(void) {
    pthread_mutex_lock(&g_lock);
    if (g_busy || g_scanning) { pthread_mutex_unlock(&g_lock); return; }
    g_cancel = false;
    g_scanning = true;
    g_busy = true;
    set_status_locked(RJS_SCANNING, "Scanning Wi-Fi for the loader...");
    pthread_mutex_unlock(&g_lock);
    if (!spawn_thread(scan_worker, NULL)) {
        pthread_mutex_lock(&g_lock);
        g_scanning = false; g_busy = false;
        set_status_locked(RJS_ERROR, "Could not start scan");
        pthread_mutex_unlock(&g_lock);
    }
}

void remote_js_send(const char *filename) {
    if (!filename || !*filename) return;
    pthread_mutex_lock(&g_lock);
    if (g_busy) { pthread_mutex_unlock(&g_lock); return; }
    if (!g_have_loader || !g_ip[0]) { pthread_mutex_unlock(&g_lock); return; }
    g_busy = true;
    g_cancel = false;
    set_status_locked(RJS_SENDING, "Preparing...");
    pthread_mutex_unlock(&g_lock);
    settings_save_last_js(filename);

    SendArgs *a = malloc(sizeof(*a));
    if (!a) {
        pthread_mutex_lock(&g_lock);
        g_busy = false;
        set_status_locked(RJS_ERROR, "Out of memory");
        pthread_mutex_unlock(&g_lock);
        return;
    }
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, filename) >= (int)sizeof(path)) {
        free(a);
        pthread_mutex_lock(&g_lock);
        g_busy = false;
        set_status_locked(RJS_ERROR, "Path too long");
        pthread_mutex_unlock(&g_lock);
        return;
    }
    snprintf(a->path, sizeof(a->path), "%s", path);
    if (!spawn_thread(send_worker, a)) {
        pthread_mutex_lock(&g_lock);
        g_busy = false;
        set_status_locked(RJS_ERROR, "Could not start send");
        pthread_mutex_unlock(&g_lock);
    }
}

void remote_js_reset(void) {
    pthread_mutex_lock(&g_lock);
    if (g_busy) { pthread_mutex_unlock(&g_lock); return; }
    g_phase = RJS_IDLE;
    g_have_loader = false;
    g_loader_count = 0;
    snprintf(g_status, sizeof(g_status), "Search for the loader");
    pthread_mutex_unlock(&g_lock);
}

RjsPhase remote_js_phase(void) {
    pthread_mutex_lock(&g_lock);
    RjsPhase p = g_phase;
    pthread_mutex_unlock(&g_lock);
    return p;
}

const char *remote_js_phase_name(void) {
    switch (remote_js_phase()) {
        case RJS_IDLE:     return "IDLE";
        case RJS_SCANNING: return "SCANNING";
        case RJS_FOUND:    return "FOUND";
        case RJS_SENDING:  return "SENDING";
        case RJS_DONE:     return "DONE";
        case RJS_ERROR:    return "ERROR";
    }
    return "?";
}

const char *remote_js_status(void) {
    pthread_mutex_lock(&g_lock);
    static char buf[192];
    snprintf(buf, sizeof(buf), "%s", g_status);
    pthread_mutex_unlock(&g_lock);
    return buf;
}

bool remote_js_busy(void) {
    pthread_mutex_lock(&g_lock);
    bool b = g_busy;
    pthread_mutex_unlock(&g_lock);
    return b;
}

bool remote_js_have_loader(void) {
    pthread_mutex_lock(&g_lock);
    bool h = g_have_loader && g_ip[0];
    pthread_mutex_unlock(&g_lock);
    return h;
}

int remote_js_loader_count(void) {
    pthread_mutex_lock(&g_lock);
    int n = g_loader_count;
    pthread_mutex_unlock(&g_lock);
    return n;
}

const char *remote_js_loader_at(int i) {
    pthread_mutex_lock(&g_lock);
    static char buf[24];
    snprintf(buf, sizeof(buf), "%s", (i >= 0 && i < g_loader_count) ? g_loader_ip[i] : "");
    pthread_mutex_unlock(&g_lock);
    return buf;
}

void remote_js_select_loader(int i) {
    pthread_mutex_lock(&g_lock);
    if (i >= 0 && i < g_loader_count) {
        snprintf(g_ip, sizeof(g_ip), "%s", g_loader_ip[i]);
        g_have_loader = true;
        set_status_locked(RJS_FOUND, "Connected to %s", g_ip);
    }
    pthread_mutex_unlock(&g_lock);
}

const char *remote_js_loader_ip_str(void) {
    pthread_mutex_lock(&g_lock);
    static char buf[64];
    snprintf(buf, sizeof(buf), "%s", g_ip);
    pthread_mutex_unlock(&g_lock);
    return buf;
}

void remote_js_set_loader_ip(const char *ip) {
    if (!ip || !*ip) return;
    pthread_mutex_lock(&g_lock);
    char *colon = strchr(ip, ':');
    if (colon) {
        size_t n = (size_t)(colon - ip);
        if (n >= sizeof(g_ip)) n = sizeof(g_ip) - 1;
        memcpy(g_ip, ip, n);
        g_ip[n] = '\0';
        int p = atoi(colon + 1);
        if (p > 0 && p < 65536) g_port = (uint16_t)p;
    } else {
        snprintf(g_ip, sizeof(g_ip), "%s", ip);
    }
    g_have_loader = g_ip[0] != '\0';
    set_status_locked(RJS_FOUND, g_have_loader ? "Connected to %s" : "No loader", g_ip);
    pthread_mutex_unlock(&g_lock);
}

bool remote_js_is_chain(const char *filename) {
    return filename && strcasestr(filename, "kaihen") != NULL;
}

bool remote_js_is_persist(const char *filename) {
    /* A file that writes the save is "persist"; the CivSwitchFS-kaiHEN chain is
     * also a persist write, so it is BOTH (chain AND persist), not one or the
     * other. */
    return filename && strcasestr(filename, "persist") != NULL;
}

const char *remote_js_log(void) {
    pthread_mutex_lock(&g_lock);
    static char buf[32768];
    snprintf(buf, sizeof(buf), "%s", g_log);
    pthread_mutex_unlock(&g_lock);
    return buf;
}

static bool seed7_is_js_fast(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char line[512];
    if (!fgets(line, sizeof(line), f)) { fclose(f); return false; }
    fclose(f);
    char *p = line;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB &&
        (unsigned char)p[2] == 0xBF) p += 3;
    char *e = p + strlen(p);
    while (e > p && (e[-1] == '\n' || e[-1] == '\r')) *--e = '\0';
    char *q = p;
    for (;;) {
        char *sep = strstr(q, " - ");
        char *s = q, *en = sep ? sep : e;
        while (s < en && (*s == ' ' || *s == '\t')) s++;
        while (en > s && (en[-1] == ' ' || en[-1] == '\t')) en--;
        if ((size_t)(en - s) == 13 && strncasecmp(s, "CIV 7 Payload", 13) == 0) return true;
        if (!sep) break;
        q = sep + 3;
    }
    return false;
}

bool remote_js_desc(const char *filename, char *out, size_t outsz) {
    if (!filename || !*filename || !out || outsz < 2) return false;
    out[0] = '\0';
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, filename) >= (int)sizeof(path))
        return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    if (has_js_suffix(filename)) {
        char line[512];
        for (int ln = 0; ln < 8 && fgets(line, sizeof(line), f); ln++) {
            char *p = line;
            if (ln == 0 && (unsigned char)p[0] == 0xEF &&
                (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
            while (*p == ' ' || *p == '\t') p++;
            if (p[0] == '/' && p[1] == '/') {
                p += 2;
                while (*p == ' ' || *p == '\t') p++;
                if (strncasecmp(p, "@desc", 5) == 0 &&
                    (p[5] == ' ' || p[5] == '\t' || p[5] == ':')) {
                    p += 5;
                    while (*p == ' ' || *p == '\t' || *p == ':') p++;
                    char *e = p + strlen(p);
                    while (e > p && (e[-1] == '\r' || e[-1] == '\n' || e[-1] == ' ' || e[-1] == '\t'))
                        *--e = '\0';
                    if (*p) {
                        snprintf(out, outsz, "%s", p);
                        fclose(f);
                        return true;
                    }
                }
            }
        }
        fclose(f);
        return false;
    }

    char line[512];
    if (fgets(line, sizeof(line), f)) {
        char *d = strcasestr(line, "desc:\"");
        if (d) {
            d += 6;
            char *end = strchr(d, '"');
            if (end && end > d) {
                size_t len = (size_t)(end - d);
                if (len >= outsz) len = outsz - 1;
                memcpy(out, d, len);
                out[len] = '\0';
                fclose(f);
                return true;
            }
        }
    }
    fclose(f);
    return false;
}

static int rjs_extract_date_key(const char *name) {
    if (!name) return 0;
    int best = 0;
    for (const char *p = name; *p; p++) {
        if (p[0] < '0' || p[0] > '9') continue;
        if (p > name && p[-1] >= '0' && p[-1] <= '9') continue;
        if (p[1] >= '0' && p[1] <= '9' && p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9') {
            int y = (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + (p[3] - '0');
            if (y >= 2000 && y <= 2099) {
                char sep = p[4];
                if (sep == '.' || sep == '-' || sep == '_') {
                    const char *q = p + 5;
                    int m = 0, md = 0;
                    while (*q >= '0' && *q <= '9' && md < 2) { m = m * 10 + (*q++ - '0'); md++; }
                    if (md > 0 && m >= 1 && m <= 12 && *q == sep) {
                        q++;
                        int d = 0, dd = 0;
                        while (*q >= '0' && *q <= '9' && dd < 2) { d = d * 10 + (*q++ - '0'); dd++; }
                        if (dd > 0 && d >= 1 && d <= 31 && !(*q >= '0' && *q <= '9')) {
                            int key = y * 10000 + m * 100 + d;
                            if (key > best) best = key;
                        }
                    }
                } else if (p[4] >= '0' && p[4] <= '9' && p[5] >= '0' && p[5] <= '9' &&
                           p[6] >= '0' && p[6] <= '9' && p[7] >= '0' && p[7] <= '9' &&
                           !(p[8] >= '0' && p[8] <= '9')) {
                    int m = (p[4] - '0') * 10 + (p[5] - '0');
                    int d = (p[6] - '0') * 10 + (p[7] - '0');
                    if (m >= 1 && m <= 12 && d >= 1 && d <= 31) {
                        int key = y * 10000 + m * 100 + d;
                        if (key > best) best = key;
                    }
                }
            }
        }
    }
    return best;
}

static bool rjs_comes_after(const char *a, const char *b, const char *last_js) {
    bool fa = settings_is_fav_js(a), fb = settings_is_fav_js(b);
    if (fa != fb) return !fa;

    int da = rjs_extract_date_key(a), db = rjs_extract_date_key(b);
    if (da != db) return da < db;

    bool pa = remote_js_is_persist(a), pb = remote_js_is_persist(b);
    if (pa != pb) return !pa;

    bool la = (last_js && last_js[0] && strcasecmp(a, last_js) == 0);
    bool lb = (last_js && last_js[0] && strcasecmp(b, last_js) == 0);
    if (la != lb) return !la;

    return strcasecmp(a, b) > 0;
}

int remote_js_list(char out[][128], int max) {
    if (!out || max <= 0) return 0;
    DIR *d = opendir(SEED7_DIR);
    if (!d) return 0;

    int n = 0;
    struct dirent *e;
    while (n < max && (e = readdir(d)) != NULL) {
        const char *name = e->d_name;
        if (name[0] == '.') continue;

        bool js = has_js_suffix(name);
        bool seed7_js = false;
        if (!js) {
            const char *dot = strrchr(name, '.');
            if (dot && (strcasecmp(dot, ".speed7") == 0 || strcasecmp(dot, ".seed7") == 0)) {
                char path[PATH_MAX];
                if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, name) < (int)sizeof(path)) {
                    struct stat st;
                    if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
                        seed7_js = seed7_is_js_fast(path);
                }
            }
        }
        if (!js && !seed7_js) continue;
        size_t nl = strlen(name);
        if (nl >= 128) nl = 127;
        memcpy(out[n], name, nl);
        out[n][nl] = '\0';
        n++;
    }
    closedir(d);

    char last_js[128] = {0};
    settings_load_last_js(last_js, sizeof(last_js));

    for (int i = 0; i < n - 1; i++) {
        for (int j = i + 1; j < n; j++) {
            if (rjs_comes_after(out[i], out[j], last_js)) {
                char tmp[128];
                memcpy(tmp, out[i], 128);
                memcpy(out[i], out[j], 128);
                memcpy(out[j], tmp, 128);
            }
        }
    }
    return n;
}
