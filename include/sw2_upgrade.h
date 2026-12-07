#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <switch.h>

/*
 * "Upgrade SW2 to 23.0.1" — offline Nintendo Switch 2 firmware update over
 * local wireless (LDN / native Local Version Matching), ported from
 * nx2-local-updater. The UI drives this state machine; every slow step runs on
 * a worker thread so the tool screen stays responsive.
 *
 * SD layout (sdmc:/switch/Seed7/localupdate/):
 *   firmwares/<NAME>/...   .cnmt + .cnmt.nca + .nca (e.g. NX2_23_0_1)
 *   prod.keys              Switch 1 Lockpick keys
 *   config.ini             optional overrides
 *   sw2_upgrade.log        session log
 */

typedef enum {
    SW2_PHASE_IDLE = 0,   /* firmware folders found, nothing verified yet     */
    SW2_PHASE_VERIFYING,  /* hashing / extracting keys on the worker          */
    SW2_PHASE_READY,      /* catalog + delivery info signed, ready to serve   */
    SW2_PHASE_STARTING,   /* LDN init + AP + servers coming up                */
    SW2_PHASE_SERVING,    /* lobby advertised, waiting for the Switch 2       */
    SW2_PHASE_JOINED,     /* Switch 2 in the lobby, waiting for the trigger   */
    SW2_PHASE_STREAMING,  /* trigger sent, NCAs streaming on TCP 55556        */
    SW2_PHASE_DONE,       /* the console finished the transfer                */
    SW2_PHASE_ERROR,      /* something failed; see sw2_status()/sw2_log_text()*/
} Sw2Phase;

#define SW2_MAX_FW_DIRS 16

/** Scan sdmc:/switch/Seed7/localupdate and load config (call once at boot). */
void sw2_upgrade_init(void);

/** Stop any running job and release the catalog/keys (call on exit). */
void sw2_upgrade_shutdown(void);

/** Firmware folders discovered under localupdate/firmwares. */
int sw2_fw_count(void);
const char *sw2_fw_name(int index);
int sw2_fw_selected(void);

/** True when Seed7 is NOT running as an application title takeover. */
bool sw2_album_mode_ok(void);

/** Verify the selected firmware + extract keys (slow, runs on a worker). */
bool sw2_prepare_async(int index);

/** Bring up the LDN lobby + nim/lcs servers. Requires a verified firmware
 *  (SW2_PHASE_READY, or a retry from SW2_PHASE_DONE / SW2_PHASE_ERROR). */
bool sw2_start_async(void);

/** Trigger the SystemUpdate (msg 0x10) once a Switch 2 has joined. */
void sw2_trigger_update(void);

void sw2_toggle_auto_start(void);
bool sw2_auto_start(void);

/** Ask the worker to stop (verify cancel or lobby teardown). */
void sw2_stop_async(void);

/** Live phase; SERVING is refined into JOINED/STREAMING from the servers. */
Sw2Phase sw2_phase(void);
bool sw2_busy(void);

/** Cheap per-folder preflight probe (no hashing). */
typedef struct {
    int ncas;           /* .nca + .cnmt.nca files */
    int content_ncas;   /* .nca files, excluding .cnmt.nca */
    int metas;          /* .cnmt files */
    bool has_sysupdate; /* a .cnmt with meta type 3 (SystemUpdate) */
    bool has_exfat;     /* exFAT / BIP bundle present */
} Sw2FwProbe;

bool sw2_prod_keys_ok(void);
const char *sw2_prod_keys_msg(void);
bool sw2_fw_probe(int index, Sw2FwProbe *out);

/** Re-scan localupdate/ (keys + firmware folders). Only when idle. */
void sw2_upgrade_refresh(void);

void sw2_verify_snapshot(unsigned int *done, unsigned int *total,
                         unsigned long long *bytes, unsigned long long *total_bytes);

/* Verified firmware summary. */
bool sw2_fw_ok(void);
int sw2_fw_nca_count(void);
int sw2_fw_meta_count(void);
bool sw2_fw_has_exfat(void);
unsigned int sw2_fw_version(void);
const char *sw2_fw_display(void);
const char *sw2_carrier_version(void);
const char *sw2_nickname(void);

/* Live server/transfer counters. */
bool sw2_client_connected(void);
bool sw2_client_joined(void);
bool sw2_trigger_sent(void);
unsigned int sw2_meta_served(void);
unsigned int sw2_content_served(void);
unsigned long long sw2_bytes(void);
unsigned long long sw2_total_bytes(void);
unsigned long long sw2_fw_total_bytes(void); /* verified catalog size in bytes */

const char *sw2_status(void);
const char *sw2_log_text(void);
