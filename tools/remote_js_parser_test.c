/* Host-side regression test: decode a CIV 7 Payload .Seed7's ---PAYLOAD--- block,
 * run the faithful payload_open_mem()/payload_send_msg() port, and dump the
 * exact bytes each message would send so they can be diffed against the
 * civ-payload-sender reference parser_test.
 *
 *   cc -O2 -I tools/host_stubs -I include -I source \
 *      tools/remote_js_parser_test.c -o /tmp/rjs_test -lpthread
 *   /tmp/rjs_test payloads/hello.Seed7 /tmp/out
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>

#include "remote_js.c"

typedef struct { int fd; char *buf; size_t len, cap; } Cap;

static void *cap_reader(void *arg) {
    Cap *c = (Cap *)arg;
    char tmp[65536];
    ssize_t n;
    while ((n = read(c->fd, tmp, sizeof(tmp))) > 0) {
        if (c->len + (size_t)n > c->cap) {
            c->cap = (c->len + (size_t)n) * 2 + 4096;
            c->buf = realloc(c->buf, c->cap);
        }
        memcpy(c->buf + c->len, tmp, (size_t)n);
        c->len += (size_t)n;
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s file.Seed7 [dumpdir]\n", argv[0]); return 64; }

    unsigned char *blob = NULL;
    size_t bloblen = 0;
    char err[192] = {0};
    if (seed7_read_payload(argv[1], &blob, &bloblen, err, sizeof(err)) != 0) {
        printf("OPEN FAIL: %s\n", err);
        return 1;
    }

    Payload p;
    if (payload_open_mem(blob, bloblen, &p, err, sizeof(err)) != 0) {
        printf("PARSE FAIL: %s\n", err);
        free(blob);
        return 1;
    }

    printf("name=%s port=%u assets=%d msgs=%d\n",
           p.name ? p.name : "(none)", p.port, p.asset_count, p.msg_count);

    for (int i = 0; i < p.msg_count; i++) {
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) { perror("socketpair"); return 2; }
        Cap c = { sv[1], NULL, 0, 0 };
        pthread_t th;
        pthread_create(&th, NULL, cap_reader, &c);
        int sr = payload_send_msg(sv[0], &p, &p.msgs[i], err, sizeof(err));
        shutdown(sv[0], SHUT_WR);
        close(sv[0]);
        pthread_join(th, NULL);
        close(sv[1]);
        if (sr != 0) { printf("SEND FAIL msg %d: %s\n", i, err); free(c.buf); return 3; }

        printf("--- msg %d output (%zu bytes) ---\n", i, c.len);
        if (argc >= 3) {
            char path[1024];
            snprintf(path, sizeof(path), "%s/msg_%d.bin", argv[2], i);
            FILE *f = fopen(path, "wb");
            if (f) { fwrite(c.buf, 1, c.len, f); fclose(f); }
        }
        free(c.buf);
    }

    payload_close(&p);
    free(blob);
    return 0;
}
