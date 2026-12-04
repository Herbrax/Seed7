/* Host end-to-end test for the remote_js send loop: starts a mock loader on
 * 127.0.0.1, drives the REAL send_worker (connect -> send -> half-close ->
 * recv -> close, once per message), and reports connections/bytes/status.
 *
 * Build:
 *   cc -O2 -I tools/host_stubs -I include -I source \
 *      tools/remote_js_e2e_test.c -o /tmp/rjs_e2e -lpthread
 * Run:
 *   /tmp/rjs_e2e payloads/civswitch-kaihen-persist-20261201.Seed7
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

#include "remote_js.c"

static int g_listen_fd;
static volatile int g_expected;
static volatile int g_conns;
static volatile size_t g_bytes;

static void *server(void *arg) {
    (void)arg;
    for (int i = 0; i < g_expected; i++) {
        int c = accept(g_listen_fd, NULL, NULL);
        if (c < 0) break;
        g_conns++;
        char buf[65536];
        ssize_t n;
        size_t total = 0;
        while ((n = recv(c, buf, sizeof(buf), 0)) > 0) total += (size_t)n;
        g_bytes += total;
        (void)send(c, "ok\n", 3, 0); /* pretend log output */
        close(c);
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s file.Seed7\n", argv[0]); return 64; }

    unsigned char *blob = NULL;
    size_t bloblen = 0;
    char err[192] = {0};
    if (seed7_read_payload(argv[1], &blob, &bloblen, err, sizeof(err)) != 0) {
        printf("OPEN FAIL: %s\n", err);
        return 1;
    }
    Payload pp;
    if (payload_open_mem(blob, bloblen, &pp, err, sizeof(err)) != 0) {
        printf("PARSE FAIL: %s\n", err);
        free(blob);
        return 1;
    }
    g_expected = pp.msg_count;
    unsigned short want_port = (unsigned short)pp.port; /* payload PORT overrides g_port */
    payload_close(&pp);
    free(blob);

    g_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (g_listen_fd < 0) { perror("socket"); return 2; }
    int on = 1;
    setsockopt(g_listen_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons(want_port);
    if (bind(g_listen_fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) { perror("bind"); return 2; }
    socklen_t sl = sizeof(sa);
    if (getsockname(g_listen_fd, (struct sockaddr *)&sa, &sl) < 0) { perror("getsockname"); return 2; }
    unsigned short port = ntohs(sa.sin_port);
    listen(g_listen_fd, 16);

    pthread_mutex_lock(&g_lock);
    snprintf(g_ip, sizeof(g_ip), "127.0.0.1");
    g_port = port;
    g_have_loader = true;
    g_cancel = false;
    g_busy = true;
    pthread_mutex_unlock(&g_lock);

    pthread_t th;
    pthread_create(&th, NULL, server, NULL);

    SendArgs *a = calloc(1, sizeof(*a));
    snprintf(a->path, sizeof(a->path), "%s", argv[1]);
    send_worker(a); /* frees a */

    /* Wake any blocking accept() if fewer connections arrived than expected. */
    shutdown(g_listen_fd, SHUT_RDWR);
    close(g_listen_fd);
    pthread_join(th, NULL);

    printf("expected_msgs=%d conns=%d total_bytes=%zu\n", g_expected, g_conns, g_bytes);
    printf("phase=%d status=%s\n", (int)g_phase, g_status);
    int ok = (g_conns == g_expected) && (g_phase == RJS_DONE);
    printf("%s\n", ok ? "E2E OK" : "E2E FAIL");
    return ok ? 0 : 1;
}
