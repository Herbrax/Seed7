#pragma once

/* Remote-JS interface used by the graphical tool screens.
 *
 * Implemented in source/remote_js.c: sends JavaScript payloads to a Switch 2
 * running the CivSwitch Remote JS Loader (TCP :9026). The screen drives the
 * payload list, loader finder, and send status through these calls.
 */

#include <stdbool.h>
#include <switch.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RJS_IDLE = 0,
    RJS_SCANNING,
    RJS_FOUND,
    RJS_SENDING,
    RJS_DONE,
    RJS_ERROR,
} RjsPhase;

void remote_js_init(void);
void remote_js_shutdown(void);

void remote_js_scan(void);
void remote_js_send(const char *filename);
void remote_js_reset(void);

RjsPhase     remote_js_phase(void);
const char  *remote_js_phase_name(void);
const char  *remote_js_status(void);
bool         remote_js_busy(void);
bool         remote_js_have_loader(void);
int          remote_js_loader_count(void);
const char  *remote_js_loader_at(int i);
void         remote_js_select_loader(int i);
const char  *remote_js_loader_ip_str(void);
void         remote_js_set_loader_ip(const char *ip);

bool         remote_js_is_chain(const char *filename);
bool         remote_js_is_persist(const char *filename);
const char  *remote_js_log(void);

/* Reads optional description from // @desc (for .js) or desc:"..." (for .Seed7). */
bool remote_js_desc(const char *filename, char *out, size_t outsz);

/* Lists candidate payload files for the UI (favorites & last-used first). */
int remote_js_list(char out[][128], int max);

#ifdef __cplusplus
}
#endif
