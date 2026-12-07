#pragma once

#include "sw2_catalog.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <switch.h>

#define SW2_NIM_DELIVERY_PORT 55556

typedef struct {
    const Sw2FirmwareCatalog *catalog;
    bool use_ldn_socket;
    atomic_bool stop_requested;
    atomic_bool client_connected;
    atomic_bool client_exited;
    atomic_ullong bytes_streamed;
    atomic_ullong total_reported;
    atomic_uint meta_served;
    atomic_uint content_served;
} Sw2NimState;

/** Start the TCP 55556 Contents Delivery server thread (LDN socket). */
bool Sw2NimServerStart(Sw2NimState *st, const Sw2FirmwareCatalog *catalog, bool use_ldn_socket);

/** Signal stop and join the server thread. */
void Sw2NimServerStop(Sw2NimState *st);
