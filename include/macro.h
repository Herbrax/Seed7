#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "seed7.h"
#include "switch_hid.h"

enum {
    SEED7_STEP_WAIT = 0,
    SEED7_STEP_KEYBOARD = 1,
    SEED7_STEP_GAMEPAD = 2,
    SEED7_STEP_STATE = 3,
};

typedef struct {
    uint8_t op;
    uint16_t duration_ms;
    uint8_t modifier;
    uint8_t keycode;
    Seed7PadReport pad;
} Seed7Step;

typedef struct {
    Seed7Step *steps;
    size_t count;
} Seed7Macro;

typedef bool (*Seed7CancelFn)(void *user);
typedef void (*Seed7ProgressFn)(unsigned step, unsigned total, void *user);

bool seed7_macro_build(const Seed7Payload *payload, Seed7Macro *out, char *err, size_t errlen);
void seed7_macro_free(Seed7Macro *macro);
bool seed7_macro_run(const Seed7Macro *macro, Seed7CancelFn cancel, void *cancel_user,
                   Seed7ProgressFn progress, void *progress_user, char *err, size_t errlen);

/* Tail of the characters most recently sent over USB (for the UI). */
const char *seed7_preview_text(void);
