/* Minimal libnx stubs so source/remote_js.c can be compiled and exercised on a
 * host for the parser/substitution regression test.
 *
 * This is NOT used by the Switch build - it exists only so
 * tools/remote_js_parser_test.c can `#include "remote_js.c"` off-device.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <sys/types.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t  s32;
typedef uint32_t Result;

#define R_SUCCEEDED(x) ((x) == 0)
#define R_FAILED(x)    ((x) != 0)

typedef enum { NifmServiceType_User = 0 } NifmServiceType;

static inline Result nifmInitialize(NifmServiceType t) { (void)t; return 0; }
static inline void   nifmExit(void) {}
static inline Result nifmGetCurrentIpConfigInfo(u32 *ip, u32 *mask, u32 *gw,
                                                u32 *d1, u32 *d2) {
    (void)ip; (void)mask; (void)gw; (void)d1; (void)d2;
    return (Result)-1; /* "no wifi" - the scan path is not exercised here */
}
static inline Result nifmGetCurrentIpAddress(u32 *ip) { (void)ip; return (Result)-1; }
static inline u64  armGetSystemTick(void) { return 0; }
static inline u64  armTicksToNs(u64 t) { return t; }
static inline void svcSleepThread(u64 ns) { (void)ns; }
