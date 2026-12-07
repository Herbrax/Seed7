#pragma once

#include <stdbool.h>

/*
 * Shared hooks for the "Upgrade SW2" modules (catalog / keys / lcs / nim).
 *
 * The UI-facing log and verify progress live in sw2_upgrade.c; the worker
 * modules report into them so the tool screen can show a live log tail and a
 * SHA-256 progress count while the firmware is being checked.
 */

void sw2_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void sw2_log_reset(void);

void sw2_verify_progress(unsigned int done, unsigned int total,
                         unsigned long long bytes, unsigned long long total_bytes);

/* Set from the UI thread when the user leaves/exits mid-verify. */
bool sw2_cancel_requested(void);
