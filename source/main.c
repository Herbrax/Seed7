#include <switch.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "carry.h"
#include "httpd.h"
#include "ldn_route.h"
#include "live.h"
#include "remote_js.h"
#include "preload.h"
#include "record.h"
#include "settings.h"
#include "sw2_upgrade.h"
#include "temp_ftp.h"
#include "switch_init.h"
#include "update.h"
#include "ui.h"
#include "usb_composite.h"
#include "usb_worker.h"

#ifndef PATH_MAX
#define PATH_MAX 1024
#endif

static bool file_exists(const char *name) {
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, name) >= (int)sizeof(path)) return false;
    return access(path, R_OK) == 0;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

#ifdef SEED7_MINTEST
    // ===== Isolation test build (make DEFINES=-DSEED7_MINTEST) =====
    // Starts NONE of the launch subsystems (no nifm/sockets in userAppInit, no
    // usb/ldn/httpd/ftp here) -- just the framebuffer. If this survives a
    // close->reopen cycle, the GPU/nv path is innocent and one of the services is
    // the culprit; if it still crashes, the framebuffer itself is implicated.
    // Fills the screen green so you can see the test build is running; exit with +.
    {
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        PadState pad;
        padInitializeDefault(&pad);
        u32 fw = 1280, fh = 720;
        if (appletGetOperationMode() == AppletOperationMode_Console) { fw = 1920; fh = 1080; }
        NWindow *win = nwindowGetDefault();
        Framebuffer fb;
        if (R_FAILED(framebufferCreate(&fb, win, fw, fh, PIXEL_FORMAT_RGBA_8888, 2))) return 1;
        framebufferMakeLinear(&fb);
        while (appletMainLoop()) {
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
            u32 stride = 0;
            u32 *px = (u32 *)framebufferBegin(&fb, &stride);
            if (px) {
                for (u32 y = 0; y < fh; y++)
                    for (u32 x = 0; x < fw; x++)
                        px[y * (stride / 4) + x] = 0xFF40C040u;  // green
                framebufferEnd(&fb);
            }
            svcSleepThread(16000000ull);
        }
        framebufferClose(&fb);
        return 0;
    }
#endif

    mkdir("sdmc:/switch", 0777);
    mkdir(SEED7_DIR, 0777);
    mkdir("sdmc:/switch/plume-usb", 0777);
    preload_payloads();
    update_init(envHasArgv() ? (const char *)envGetArgv() : NULL);

    char ip[64];
    local_ip(ip, sizeof(ip));
    unsigned short port = settings_load_port();
    app_init(port);
    app_set_ip(ip);
    sw2_upgrade_init();
    live_init();
    carry_init();
    record_init();
    if (file_exists(SEED7_DEFAULT_FILE)) app_set_selected(SEED7_DEFAULT_FILE);

    // Probe LDN at boot, then immediately hand the radio back so normal
    // Wi-Fi reconnects and the web server can come up -- same as pressing
    // Stop on the LDN tab. A later scan re-initialises the service on demand.
#ifndef SEED7_NO_LDN
    ldn_route_init();
    ldn_route_stop();
#endif
#ifndef SEED7_NO_JS
    remote_js_init();
#endif
    local_ip(ip, sizeof(ip));
    app_set_ip(ip);

    bool worker = false;
#ifndef SEED7_NO_USB
    Result rc = usb_composite_init();
    if (R_SUCCEEDED(rc)) {
        worker = usb_worker_start();
        if (!worker) usb_composite_exit();
    }
#endif

#ifndef SEED7_NO_HTTPD
    if (httpd_start(port) != 0) {
        app_mark_finished(false, "web server failed to start");
    }
#endif
#ifndef SEED7_NO_FTP
    /* TEMP-FTP: diagnostic-only. Remove this call before release. */
    temp_ftp_start();
#endif

    app_exit_trace("=== start ===");
    seed7_ui_run();
    app_exit_trace("main: ui returned");
#ifndef SEED7_NO_LDN
    ldn_route_shutdown();
#endif
#ifndef SEED7_NO_FTP
    temp_ftp_stop();
#endif
#ifndef SEED7_NO_HTTPD
    httpd_stop();
#endif
    app_exit_trace("main: httpd stopped");
#ifndef SEED7_NO_USB
    if (worker) usb_worker_stop();
    else usb_composite_exit();
#endif
    (void)worker;
    app_exit_trace("main: worker stopped");
    return 0;
}
