#include <switch.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "switch_init.h"

/* Match chiral-ftp, which runs the same libmicrohttpd + bsd sockets on the
 * same platform and exits cleanly. 8 fs sessions, and the socket driver's
 * buffers sized the way chiral/mtheall's ftpd size them. We intentionally do
 * NOT set __nx_heap_size: under hbloader the heap comes from the homebrew ABI
 * anyway, and capping it starves the socket driver's transfer memory. */
u32 __nx_fs_num_sessions = 3;  // was 8; back to the libnx default

/* The GPU (nvdrv) transfer-memory block defaults to 8 MB. Seed7 renders in
 * software to a linear framebuffer and issues no 3D/GPU command buffers, so it
 * needs a fraction of that. This is the allocation that NULL-derefs on a tight
 * relaunch (nvInitialize -> tmemCreate -> memset). 3 MB is the long-standing
 * libnx default, proven safe for a linear framebuffer, and frees 5 MB. */
u32 __nx_nv_transfermem_size = 3 * 1024 * 1024;

/* Socket buffers at libnx's DEFAULT sizes (what ordinary homebrew use). The old
 * config (1-4 MB buffers at sb_efficiency 8) made the BSD driver reserve a very
 * large transfer-memory block in userAppInit -- before nvInitialize -- which on a
 * tight relaunch left too little for the 3 MB nv allocation (the reopen crash).
 * This is the one heavyweight thing the chiral base shares with chiral-ftp, and
 * it's why only those two apps crash on reopen. Uploads still work, just with
 * smaller windows. */
/* Socket buffer pool. sb_efficiency sizes the BSD transfer-memory block (libnx
 * _bsdGetTransferMemSizeForConfig: efficiency * sum(max bufs)); num_bsd_sessions
 * is the count of concurrent BSD IPC sessions (a blocking poll/recv/connect
 * holds one) and costs no transfer memory.
 *
 * KEEP THIS AT 4 / 8. On-device testing (Dec 2026, builds "test1" 4/8 vs
 * "test2" 2/4) showed 2/4 drops/stalls payload sends once httpd + temp-ftp +
 * the RemoteJS worker are all live -- the pool is too small. 4/8 sends cleanly.
 *
 * This is NOT the reopen-crash knob: the reopen crash was network worker threads
 * still parked in a BSD call when socketExit() ran, fixed in remote_js.c (every
 * wait sliced + cancel-aware) and the LDN teardown. 4/8 reopens fine. Do not
 * "fix" a reopen crash by shrinking this; check the workers first. */
static const SocketInitConfig s_socket_config = {
    .tcp_tx_buf_size     = 0x8000,    // 32 KB
    .tcp_rx_buf_size     = 0x10000,   // 64 KB
    .tcp_tx_buf_max_size = 0x40000,   // 256 KB
    .tcp_rx_buf_max_size = 0x40000,   // 256 KB
    .udp_tx_buf_size     = 0x2400,
    .udp_rx_buf_size     = 0xA500,
    .sb_efficiency       = 4,         // confirmed: 2 stalls sends; keep at 4
    .num_bsd_sessions    = 8,         // httpd + temp-ftp + LDN + scan + send
    .bsd_service_type    = BsdServiceType_User,
};

void userAppInit(void) {
    appletSetAutoSleepDisabled(true);
#if !defined(SEED7_MINTEST) && !defined(SEED7_NO_SOCKET)
    nifmInitialize(NifmServiceType_User);
    SocketInitConfig sys_cfg = s_socket_config;
    sys_cfg.bsd_service_type = BsdServiceType_System;
    if (R_FAILED(socketInitialize(&sys_cfg))) {
        socketInitialize(&s_socket_config);
    }
#endif
}

void userAppExit(void) {
#if !defined(SEED7_MINTEST) && !defined(SEED7_NO_SOCKET)
    socketExit();
    nifmExit();
#endif
    appletSetAutoSleepDisabled(false);
}

void local_ip(char *buf, size_t size) {
    snprintf(buf, size, "unknown");
    u32 ip = 0, mask = 0, gw = 0, dns1 = 0, dns2 = 0;
    if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gw, &dns1, &dns2)) && ip) {
        struct in_addr addr;
        addr.s_addr = ip;
        if (inet_ntop(AF_INET, &addr, buf, (socklen_t)size)) return;
    }
    ip = 0;
    if (R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)) && ip) {
        struct in_addr addr;
        addr.s_addr = ip;
        if (inet_ntop(AF_INET, &addr, buf, (socklen_t)size)) return;
    }
    struct in_addr host;
    host.s_addr = htonl((in_addr_t)gethostid());
    if (host.s_addr && host.s_addr != htonl(INADDR_LOOPBACK)) {
        inet_ntop(AF_INET, &host, buf, (socklen_t)size);
    }
}
