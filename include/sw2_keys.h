#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <switch.h>

/**
 * Extract the 32-byte SystemDeliveryInfo HMAC-SHA256 key in RAM from Switch 1's
 * installed `ns` Program NCA using user-supplied prod.keys, and verify it
 * cryptographically via nsGetSystemDeliveryInfo().
 */
bool Sw2KeysHmacKey(u8 out_key[32], const char *app_dir);

/**
 * Cheap preflight check: prod.keys exists and contains a valid header_key.
 * Does NOT decrypt NCAs; the full check happens during verification.
 */
bool Sw2KeysProbe(const char *app_dir, char *reason, size_t reason_len);

/**
 * Extract the 16-byte qlaunch LCS LDN passphrase in RAM from Switch 1's
 * installed `qlaunch` Program NCA using user-supplied prod.keys.
 */
bool Sw2KeysLcsPassphrase(u8 out_passphrase[16], const char *app_dir);
