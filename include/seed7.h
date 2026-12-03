#pragma once

#include <stdbool.h>
#include <stddef.h>

#define SEED7_MAX_BYTES (4u * 1024u * 1024u)
#define SEED7_SEPARATOR "---BEGIN---"
#define SEED7_END_MARKER "---END---"

/* A file declares one or two of these in its header line. The tokens written
 * in the file are "Text", "Civ7LDN" and "Script" (see seed7.c). */
enum {
    SEED7_TYPE_TEXT    = 1 << 0, /* typed over USB keyboard into a text field */
    SEED7_TYPE_CIV7LDN = 1 << 1, /* injected into Civ 7 chat over LDN          */
    SEED7_TYPE_SCRIPT  = 1 << 2, /* timed gamepad/keyboard macro (@key/@pad)   */
    SEED7_TYPE_JS      = 1 << 3, /* combined RemoteJS payload + save template  */
    SEED7_TYPE_SLE     = 1 << 4, /* Seedsow Lua Editor: one text chunk per line */
    SEED7_TYPE_ARTEMIS = 1 << 5, /* Artemis Loader HTTP op bundle                  */
};

typedef struct {
    char *data;
    char **lines;
    int line_count;
    bool header_valid; /* header parsed with a recognised type */
    int types;         /* bitmask of SEED7_TYPE_* (1 or 2 set) */
    char title[128];
    char desc[256];
    char filename[128];
    char error[192];
} Seed7Payload;

/* Convenience predicates over the type bitmask. */
static inline bool seed7_is_text(const Seed7Payload *p) { return (p->types & SEED7_TYPE_TEXT) != 0; }
static inline bool seed7_is_ldn(const Seed7Payload *p) { return (p->types & SEED7_TYPE_CIV7LDN) != 0; }
static inline bool seed7_is_script(const Seed7Payload *p) { return (p->types & SEED7_TYPE_SCRIPT) != 0; }
static inline bool seed7_is_js(const Seed7Payload *p) { return (p->types & SEED7_TYPE_JS) != 0; }
static inline bool seed7_is_sle(const Seed7Payload *p) { return (p->types & SEED7_TYPE_SLE) != 0; }
static inline bool seed7_is_artemis(const Seed7Payload *p) { return (p->types & SEED7_TYPE_ARTEMIS) != 0; }

bool seed7_parse_file(const char *path, Seed7Payload *out);
void seed7_free(Seed7Payload *payload);
bool seed7_name_ok(const char *name);
bool seed7_upload_name_ok(const char *name);
