#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool local_ap_start(void);
void local_ap_stop(void);
void local_ap_shutdown(void);

bool local_ap_active(void);
bool local_ap_starting(void);

const char *local_ap_ssid(void);
const char *local_ap_pass(void);
const char *local_ap_ip_str(void);
const char *local_ap_status(void);
int         local_ap_channel(void);

bool local_ap_ip_mask(uint32_t *ip_out, uint32_t *mask_out);

int  local_ap_client_count(void);
bool local_ap_client_ip_at(int index, char *out, size_t outsz);

uint32_t local_ap_dns_allowed(void);
uint32_t local_ap_dns_blocked(void);
uint32_t local_ap_http_hits(void);
bool     local_ap_dhcp_active(void);
uint32_t local_ap_dhcp_leases(void);

#ifdef __cplusplus
}
#endif
