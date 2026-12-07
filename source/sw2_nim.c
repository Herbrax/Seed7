#include "sw2_nim.h"
#include "sw2_common.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#define DELIVERY_MAGIC_REQUEST 0x7152444Cu /* "LDRq" */
#define DELIVERY_MAGIC_REPLY   0x7352444Cu /* "LDRs" */

#define MSG_EXIT                           0
#define MSG_GET_META_PACKAGED_CONTENT_INFO 1
#define MSG_GET_CONTENT                    2
#define MSG_UPDATE_PROGRESS                4

#define STREAM_CHUNK_SIZE (128 * 1024)

static pthread_t g_nim_thread;
static bool g_nim_started = false;

static void ConfigureLdnSocket(int fd) {
    u64 one = 1;
    setsockopt(fd, SOL_SOCKET, SO_VENDOR + 0x1, &one, sizeof(one));
}

static bool SendAll(int fd, const void *buf, size_t len) {
    const u8 *p = (const u8 *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static int RecvExact(int fd, void *buf, size_t len) {
    u8 *p = (u8 *)buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n == 0) return (got == 0) ? 0 : -1;
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        got += (size_t)n;
    }
    return 1;
}

static bool SendReplyHeader(int fd, u8 msg_id, s64 data_size) {
    u8 hdr[16] = {0};
    u32 magic = DELIVERY_MAGIC_REPLY;
    memcpy(hdr + 0, &magic, 4);
    hdr[4] = msg_id;
    hdr[5] = 0;
    memset(hdr + 6, 0, 2);
    memcpy(hdr + 8, &data_size, 8);
    return SendAll(fd, hdr, sizeof(hdr));
}

static void HandleNimSession(Sw2NimState *st, int cli, u32 peer_ip) {
    sw2_log("nim: Switch 2 connected (%u.%u.%u.%u)",
            (peer_ip >> 24) & 0xffu, (peer_ip >> 16) & 0xffu,
            (peer_ip >> 8) & 0xffu, peer_ip & 0xffu);
    atomic_store(&st->client_connected, true);

    static u8 chunk_buf[STREAM_CHUNK_SIZE];

    while (!atomic_load(&st->stop_requested)) {
        u8 hdr[16];
        int r = RecvExact(cli, hdr, sizeof(hdr));
        if (r == 0) {
            sw2_log("nim: client closed connection");
            break;
        }
        if (r < 0) {
            sw2_log("nim: recv header error (errno=%d)", errno);
            break;
        }

        u32 magic = 0;
        u16 meta_size = 0;
        s64 data_size = 0;
        memcpy(&magic, hdr + 0, 4);
        u8 msg_id = hdr[4];
        memcpy(&meta_size, hdr + 6, 2);
        memcpy(&data_size, hdr + 8, 8);

        if (magic != DELIVERY_MAGIC_REQUEST || data_size < 0 || meta_size > 0x1000) {
            sw2_log("nim: bad header magic=0x%08x id=%u meta=%u sz=%lld",
                    magic, msg_id, meta_size, (long long)data_size);
            break;
        }

        /* Drain optional extra metadata bytes ignored by nim. */
        size_t rem_meta = meta_size;
        while (rem_meta > 0) {
            u8 sink[128];
            size_t step = rem_meta < sizeof(sink) ? rem_meta : sizeof(sink);
            if (RecvExact(cli, sink, step) <= 0) goto done;
            rem_meta -= step;
        }

        if (msg_id == MSG_EXIT) {
            sw2_log("nim: Exit received (metas=%u files=%u bytes=%llu)",
                    atomic_load(&st->meta_served),
                    atomic_load(&st->content_served),
                    (unsigned long long)atomic_load(&st->bytes_streamed));
            atomic_store(&st->client_exited, true);
            break;
        } else if (msg_id == MSG_GET_META_PACKAGED_CONTENT_INFO) {
            if (data_size != 16) {
                sw2_log("nim: cmd1 invalid data_size=%lld", (long long)data_size);
                break;
            }
            u8 key_raw[16];
            if (RecvExact(cli, key_raw, sizeof(key_raw)) <= 0) break;

            u64 tid = 0;
            u32 ver = 0;
            memcpy(&tid, key_raw + 0, 8);
            memcpy(&ver, key_raw + 8, 4);
            u8 mtype = key_raw[12];

            if (mtype == 3 || atomic_load(&st->meta_served) < 3) {
                sw2_log("nim: cmd1 GetMetaPackagedContentInfo tid=0x%016llx ver=0x%08x type=%u",
                        (unsigned long long)tid, ver, mtype);
            }

            const Sw2CatalogMeta *meta = Sw2CatalogFindMeta(st->catalog, tid, ver, mtype);
            if (!meta) {
                sw2_log("nim: meta missing tid=0x%016llx ver=0x%08x type=%u",
                        (unsigned long long)tid, ver, mtype);
                break;
            }
            if (!SendReplyHeader(cli, MSG_GET_META_PACKAGED_CONTENT_INFO, sizeof(meta->packaged_info)) ||
                !SendAll(cli, meta->packaged_info, sizeof(meta->packaged_info))) {
                sw2_log("nim: failed sending packaged info");
                break;
            }
            atomic_fetch_add(&st->meta_served, 1);
        } else if (msg_id == MSG_GET_CONTENT) {
            if (data_size != 24) {
                sw2_log("nim: cmd2 invalid data_size=%lld", (long long)data_size);
                break;
            }
            u8 arg[24];
            if (RecvExact(cli, arg, sizeof(arg)) <= 0) break;
            const u8 *cid = arg;

            const Sw2CatalogFile *fe = Sw2CatalogFindFile(st->catalog, cid);
            if (!fe) {
                sw2_log("nim: missing NCA for ContentId!");
                break;
            }
            FILE *f = fopen(fe->path, "rb");
            if (!f) {
                sw2_log("nim: cannot open %s", fe->path);
                break;
            }
            if (!SendReplyHeader(cli, MSG_GET_CONTENT, (s64)fe->size)) {
                fclose(f);
                break;
            }

            bool io_ok = true;
            u64 sent_file = 0;
            while (sent_file < fe->size && !atomic_load(&st->stop_requested)) {
                size_t to_read = STREAM_CHUNK_SIZE;
                if (fe->size - sent_file < to_read) {
                    to_read = (size_t)(fe->size - sent_file);
                }
                size_t rd = fread(chunk_buf, 1, to_read, f);
                if (rd != to_read) {
                    io_ok = false;
                    break;
                }
                if (!SendAll(cli, chunk_buf, rd)) {
                    io_ok = false;
                    break;
                }
                sent_file += rd;
                atomic_fetch_add(&st->bytes_streamed, rd);
            }
            fclose(f);
            if (!io_ok) {
                sw2_log("nim: stream aborted on %s", fe->path);
                break;
            }
            unsigned int n = atomic_fetch_add(&st->content_served, 1) + 1;
            if (fe->size >= 65536 || (n % 25 == 0)) {
                sw2_log("nim: [%u] sent %llu B (total %llu / %llu B)",
                        n, (unsigned long long)fe->size,
                        (unsigned long long)atomic_load(&st->bytes_streamed),
                        (unsigned long long)atomic_load(&st->total_reported));
            }
        } else if (msg_id == MSG_UPDATE_PROGRESS) {
            if (data_size != 8) break;
            s64 tot = 0;
            if (RecvExact(cli, &tot, sizeof(tot)) <= 0) break;
            if (tot >= 0) atomic_store(&st->total_reported, (unsigned long long)tot);
            if (!SendReplyHeader(cli, MSG_UPDATE_PROGRESS, 0)) break;
            sw2_log("nim: UpdateProgress total = %lld bytes", (long long)tot);
        } else {
            sw2_log("nim: unknown cmd id=%u", msg_id);
            break;
        }
    }

done:
    close(cli);
    atomic_store(&st->client_connected, false);
}

static void *NimServerThread(void *arg) {
    Sw2NimState *st = (Sw2NimState *)arg;

    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) {
        sw2_log("nim: socket() failed errno=%d", errno);
        return NULL;
    }

    int opt = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    if (st->use_ldn_socket) {
        ConfigureLdnSocket(lfd);
    }

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(SW2_NIM_DELIVERY_PORT);

    if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(lfd, 2) < 0) {
        sw2_log("nim: bind/listen %u failed errno=%d", SW2_NIM_DELIVERY_PORT, errno);
        close(lfd);
        return NULL;
    }

    sw2_log("nim: TCP server listening on port %u (%s)",
            SW2_NIM_DELIVERY_PORT, st->use_ldn_socket ? "LDN" : "LAN");

    bool sel_err_logged = false;
    while (!atomic_load(&st->stop_requested)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(lfd, &rfds);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 250000 };
        int sel = select(lfd + 1, &rfds, NULL, NULL, &tv);
        if (sel < 0) {
            if (errno != EINTR && !sel_err_logged) {
                sw2_log("nim: select error errno=%d", errno);
                sel_err_logged = true;
            }
            continue;
        }
        if (sel == 0) continue;

        struct sockaddr_in peer = {0};
        socklen_t plen = sizeof(peer);
        int cli = accept(lfd, (struct sockaddr *)&peer, &plen);
        if (cli >= 0) {
            if (st->use_ldn_socket) {
                ConfigureLdnSocket(cli);
            }
            HandleNimSession(st, cli, ntohl(peer.sin_addr.s_addr));
        } else if (errno != EINTR && errno != EWOULDBLOCK && errno != EAGAIN) {
            sw2_log("nim: accept error errno=%d", errno);
        }
    }

    close(lfd);
    sw2_log("nim: TCP server stopped");
    return NULL;
}

bool Sw2NimServerStart(Sw2NimState *st, const Sw2FirmwareCatalog *catalog, bool use_ldn_socket) {
    memset(st, 0, sizeof(*st));
    st->catalog = catalog;
    st->use_ldn_socket = use_ldn_socket;
    atomic_init(&st->stop_requested, false);
    atomic_init(&st->client_connected, false);
    atomic_init(&st->client_exited, false);
    atomic_init(&st->bytes_streamed, 0);
    atomic_init(&st->total_reported, 0);
    atomic_init(&st->meta_served, 0);
    atomic_init(&st->content_served, 0);

    if (pthread_create(&g_nim_thread, NULL, NimServerThread, st) != 0) {
        sw2_log("nim: pthread_create failed");
        return false;
    }
    g_nim_started = true;
    return true;
}

void Sw2NimServerStop(Sw2NimState *st) {
    if (!g_nim_started) return;
    atomic_store(&st->stop_requested, true);
    pthread_join(g_nim_thread, NULL);
    g_nim_started = false;
}
