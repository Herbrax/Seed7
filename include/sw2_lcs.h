#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <switch.h>

#define SW2_LCS_CTRL_PORT 55555 /* 0xD903 */

typedef struct {
    u32 sender_ip_host;
    NsSystemDeliveryInfo delivery_info;
    char host_nickname[128];

    atomic_bool stop_requested;
    atomic_bool auto_start;
    atomic_bool trigger_now;
    atomic_bool client_joined;
    atomic_bool trigger_sent;
    atomic_bool client_done;
} Sw2LcsState;

/** Build the 256-byte LcsAdvertiseData buffer matching qlaunch FUN_00421668 / FUN_00421928. */
void Sw2LcsBuildAdvertiseData(u8 out[256],
                              const char *nickname,
                              u32 session_token,
                              bool accept_join,
                              u8 current_members,
                              u8 max_members,
                              u8 lobby_state,
                              bool has_carrier,
                              u64 carrier_title_id,
                              u64 carrier_size,
                              const char *carrier_display_version);

/** Start the TCP 55555 LcsHost lobby server thread. */
bool Sw2LcsServerStart(Sw2LcsState *st,
                       u32 sender_ip_host,
                       const NsSystemDeliveryInfo *delivery_info,
                       const char *host_nickname,
                       bool auto_start);

/** Trigger msg 0x10 SystemUpdate start if waiting in lobby. */
void Sw2LcsTrigger(Sw2LcsState *st);

/** Signal stop and join the LCS server thread. */
void Sw2LcsServerStop(Sw2LcsState *st);
