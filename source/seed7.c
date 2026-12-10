#include "seed7.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *base_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static bool name_safe(const char *name) {
    if (!name || !name[0]) return false;
    size_t len = strlen(name);
    if (len >= 120) return false;
    if (name[0] == '.') return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        unsigned char c = *p;
        if (c < 0x20 || c == 0x7f) return false;
        if (c == '/' || c == '\\' || c == ':') return false;
    }
    if (strstr(name, "..")) return false;
    return true;
}

bool seed7_name_ok(const char *name) {
    if (!name_safe(name)) return false;
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    return strcasecmp(dot, ".speed7") == 0 || strcasecmp(dot, ".seed7") == 0;
}

/* Upload also accepts standalone .js payloads (stored next to the .Seed7). */
bool seed7_upload_name_ok(const char *name) {
    if (!name_safe(name)) return false;
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    return strcasecmp(dot, ".speed7") == 0 || strcasecmp(dot, ".seed7") == 0;
}

static bool is_end_marker(const char *line) {
    size_t n = strlen(SEED7_END_MARKER);
    if (strncmp(line, SEED7_END_MARKER, n) != 0) return false;
    for (const char *p = line + n; *p; p++) {
        if (*p != ' ' && *p != '\t') return false;
    }
    return true;
}

static void rtrim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = '\0';
}

/* Header line:  <Title> - <Type>[ - <Type2>] - desc:"<description>"
 * Fields separated by " - ". Type tokens (case-insensitive): Text, Civ7LDN,
 * Script. desc:"..." may sit anywhere and may itself contain " - " inside the
 * quotes. Unknown fields are ignored. Fills title + desc and returns the type
 * bitmask (0 if none recognised). */
static int parse_header(const char *line, char *title, size_t title_size,
                        char *desc, size_t desc_size) {
    title[0] = '\0';
    desc[0] = '\0';

    char work[512];
    snprintf(work, sizeof(work), "%s", line);

    /* Extract desc:"..." first, since its value can contain " - ". */
    char *d = strstr(work, "desc:\"");
    if (d) {
        char *v = d + 6;
        char *endq = strchr(v, '"');
        size_t dl = endq ? (size_t)(endq - v) : strlen(v);
        if (dl >= desc_size) dl = desc_size - 1;
        memcpy(desc, v, dl);
        desc[dl] = '\0';
        char *cut = d;                                   /* drop the whole field */
        if (cut - work >= 3 && strncmp(cut - 3, " - ", 3) == 0) cut -= 3;
        *cut = '\0';
    }

    int types = 0;
    char *p = work;
    char *sep = strstr(p, " - ");
    if (!sep) {                                          /* title only */
        snprintf(title, title_size, "%s", p);
        rtrim(title);
        return 0;
    }
    size_t tl = (size_t)(sep - p);
    if (tl >= title_size) tl = title_size - 1;
    memcpy(title, p, tl);
    title[tl] = '\0';
    rtrim(title);

    for (p = sep + 3; p && *p;) {
        char *next = strstr(p, " - ");
        size_t fl = next ? (size_t)(next - p) : strlen(p);
        char tok[64];
        if (fl >= sizeof(tok)) fl = sizeof(tok) - 1;
        memcpy(tok, p, fl);
        tok[fl] = '\0';
        rtrim(tok);
        if (strcasecmp(tok, "Text") == 0) types |= SEED7_TYPE_TEXT;
        else if (strcasecmp(tok, "Civ7LDN") == 0) types |= SEED7_TYPE_CIV7LDN;
        else if (strcasecmp(tok, "Script") == 0) types |= SEED7_TYPE_SCRIPT;
        else if (strcasecmp(tok, "CIV 7 Payload") == 0) types |= SEED7_TYPE_JS;
        else if (strcasecmp(tok, "Artemis Payload") == 0) types |= SEED7_TYPE_ARTEMIS;
        if (!next) break;
        p = next + 3;
    }
    return types;
}

bool seed7_parse_file(const char *path, Seed7Payload *out) {
    memset(out, 0, sizeof(*out));
    snprintf(out->filename, sizeof(out->filename), "%s", base_name(path));

    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(out->error, sizeof(out->error), "cannot open %s", path);
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        snprintf(out->error, sizeof(out->error), "cannot seek");
        return false;
    }
    long size = ftell(f);
    if (size < 0 || (unsigned long)size > SEED7_MAX_BYTES) {
        fclose(f);
        snprintf(out->error, sizeof(out->error), "file too large");
        return false;
    }
    rewind(f);
    char *data = malloc((size_t)size + 1);
    if (!data) {
        fclose(f);
        snprintf(out->error, sizeof(out->error), "out of memory");
        return false;
    }
    size_t got = fread(data, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(data);
        snprintf(out->error, sizeof(out->error), "short read");
        return false;
    }
    data[size] = '\0';
    out->data = data;

    char *scan = data;
    if ((size_t)size >= 3 && (unsigned char)scan[0] == 0xEF &&
        (unsigned char)scan[1] == 0xBB && (unsigned char)scan[2] == 0xBF) {
        scan += 3;
    }
    size_t newline_count = 0;
    for (char *p = scan; *p; p++) {
        if (*p == '\n') newline_count++;
    }

    size_t max_lines = newline_count + 2;
    char **raw = malloc(max_lines * sizeof(char *));
    if (!raw) {
        free(data);
        out->data = NULL;
        snprintf(out->error, sizeof(out->error), "out of memory");
        return false;
    }
    int raw_count = 0;
    char *start = scan;
    for (char *q = scan;; q++) {
        if (*q == '\n' || *q == '\0') {
            bool end = (*q == '\0');
            *q = '\0';
            if (q > start && q[-1] == '\r') q[-1] = '\0';
            if ((size_t)raw_count < max_lines) raw[raw_count++] = start;
            start = q + 1;
            if (end) break;
        }
    }
    while (raw_count > 0 && raw[raw_count - 1][0] == '\0') raw_count--;

    int first_body = 0;
    if (raw_count >= 2 && strcmp(raw[1], SEED7_SEPARATOR) == 0) {
        out->types = parse_header(raw[0], out->title, sizeof(out->title),
                                  out->desc, sizeof(out->desc));
        out->header_valid = true;   /* has the <header>/---BEGIN--- structure */
        first_body = 2;
    } else {
        out->header_valid = false;
        first_body = 0;
    }

    int body_count = 0;
    for (int i = first_body; i < raw_count; i++) {
        if (is_end_marker(raw[i])) break;
        body_count++;
    }
    char **lines = malloc((size_t)(body_count ? body_count : 1) * sizeof(char *));
    if (!lines) {
        free(raw);
        free(data);
        out->data = NULL;
        snprintf(out->error, sizeof(out->error), "out of memory");
        return false;
    }
    int n = 0;
    for (int i = first_body; i < raw_count; i++) {
        if (is_end_marker(raw[i])) break;
        lines[n++] = raw[i];
    }
    free(raw);

    /* Optional ---POPUP / ---ENDPOPUP block at the top of the body.
     * The text in between is kept verbatim (newline-joined) and the block is
     * removed from the lines[] array so downstream consumers never see it. */
    if (n > 0 && strcmp(lines[0], SEED7_POPUP_BEGIN) == 0) {
        int end = -1;
        for (int i = 1; i < n; i++) {
            if (strcmp(lines[i], SEED7_POPUP_END) == 0) { end = i; break; }
        }
        if (end > 0) {
            size_t used = 0;
            out->popup[0] = '\0';
            for (int i = 1; i < end; i++) {
                size_t ll = strlen(lines[i]);
                if (used + ll + 2 >= sizeof(out->popup)) break;
                if (used > 0) out->popup[used++] = '\n';
                memcpy(out->popup + used, lines[i], ll);
                used += ll;
                out->popup[used] = '\0';
            }
            int shift = end + 1;
            int dst = 0;
            for (int i = shift; i < n; i++) lines[dst++] = lines[i];
            n = dst;
        }
    }

    out->lines = lines;
    out->line_count = n;

    /* Types come from the header. If the header declared none (legacy or
     * malformed file), fall back to a body sniff so the file is still usable:
     * a @-prefixed first line is a Script, otherwise Text. */
    if (out->types == 0) {
        if (out->line_count > 0 && out->lines[0][0] == '@') out->types = SEED7_TYPE_SCRIPT;
        else if (out->line_count > 0) out->types = SEED7_TYPE_TEXT;
    }

    return true;
}

void seed7_free(Seed7Payload *payload) {
    if (!payload) return;
    free(payload->lines);
    free(payload->data);
    memset(payload, 0, sizeof(*payload));
}
