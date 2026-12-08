#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Start/stop the Switch 1 lp2p WPA2-PSK SoftAP + Switch 2 DNS (:53) + HTTP (:80) + DHCP (:67). */
bool local_ap_start(void);
void local_ap_stop(void);

bool local_ap_active(void);
bool local_ap_starting(void);

const char *local_ap_ssid(void);
const char *local_ap_pass(void);
const char *local_ap_ip_str(void);
const char *local_ap_status(void);
int         local_ap_channel(void);

/* Network-byte-order IPv4 address and mask of the active AP (false if inactive). */
bool local_ap_ip_mask(uint32_t *ip_out, uint32_t *mask_out);

/* Connected Switch 2 clients (from lp2pGetMembers + DHCP/DNS/HTTP traffic). */
int         local_ap_client_count(void);
const char *local_ap_client_ip_at(int index);

/* Live counters and DHCP status for UI feedback. */
uint32_t local_ap_dns_allowed(void);
uint32_t local_ap_dns_blocked(void);
uint32_t local_ap_http_hits(void);
bool     local_ap_dhcp_active(void);
uint32_t local_ap_dhcp_leases(void);

#ifdef __cplusplus
}
#endif
