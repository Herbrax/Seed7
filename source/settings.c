#include "settings.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    unsigned short port;
    int            ap_channel;
    char           last_js[128];
    char           fav_js[SEED7_MAX_FAVS][128];
    int            fav_count;
    bool           skip_disclaimer;
    int            ui_mode;
} Seed7Settings;

static int sanitize_channel(int ch) {
    if (ch == 1 || ch == 6 || ch == 11) return ch;
    return SEED7_DEFAULT_AP_CHANNEL;
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static const char *parse_json_str(const char *p, char *out, size_t outsz) {
    p = skip_ws(p);
    if (*p != '"') return NULL;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        if (out && outsz > 1 && i + 1 < outsz) out[i++] = *p;
        p++;
    }
    if (out && outsz > 0) out[i] = '\0';
    return (*p == '"') ? (p + 1) : NULL;
}

static void write_json_str(FILE *f, const char *s) {
    fputc('"', f);
    for (; s && *s; s++) {
        if (*s == '"' || *s == '\\') fputc('\\', f);
        if ((unsigned char)*s >= 0x20) fputc(*s, f);
    }
    fputc('"', f);
}

static void settings_load_all(Seed7Settings *s) {
    memset(s, 0, sizeof(*s));
    s->port = SEED7_DEFAULT_PORT;
    s->ap_channel = SEED7_DEFAULT_AP_CHANNEL;

    FILE *f = fopen(SEED7_SETTINGS_PATH, "rb");
    if (!f) return;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    const char *key = strstr(buf, "\"port\"");
    if (key) {
        const char *colon = strchr(key, ':');
        if (colon) {
            int port = atoi(colon + 1);
            if (port > 0 && port <= 65535) s->port = (unsigned short)port;
        }
    }

    key = strstr(buf, "\"ap_channel\"");
    if (key) {
        const char *colon = strchr(key, ':');
        if (colon) s->ap_channel = sanitize_channel(atoi(colon + 1));
    }

    key = strstr(buf, "\"last_js\"");
    if (key) {
        const char *colon = strchr(key, ':');
        if (colon) parse_json_str(colon + 1, s->last_js, sizeof(s->last_js));
    }

    key = strstr(buf, "\"fav_js\"");
    if (key) {
        const char *arr = strchr(key, '[');
        if (arr) {
            const char *p = arr + 1;
            while (*p && s->fav_count < SEED7_MAX_FAVS) {
                p = skip_ws(p);
                if (*p == ']') break;
                if (*p == ',') { p++; continue; }
                char item[128] = {0};
                const char *next = parse_json_str(p, item, sizeof(item));
                if (!next) break;
                if (item[0]) {
                    snprintf(s->fav_js[s->fav_count], sizeof(s->fav_js[0]), "%s", item);
                    s->fav_count++;
                }
                p = next;
            }
        }
    }

    key = strstr(buf, "\"skip_disclaimer\"");
    if (key) {
        const char *colon = strchr(key, ':');
        if (colon) {
            const char *v = skip_ws(colon + 1);
            s->skip_disclaimer = (strncmp(v, "true", 4) == 0 || *v == '1');
        }
    }

    key = strstr(buf, "\"ui_mode\"");
    if (key) {
        const char *colon = strchr(key, ':');
        if (colon) {
            int m = atoi(colon + 1);
            s->ui_mode = (m == 1) ? 1 : 0;
        }
    }
}

static bool settings_save_all(const Seed7Settings *s) {
    FILE *f = fopen(SEED7_SETTINGS_PATH, "wb");
    if (!f) return false;
    fprintf(f, "{\"port\":%u,\"ap_channel\":%d,\"last_js\":",
            (unsigned)s->port, sanitize_channel(s->ap_channel));
    write_json_str(f, s->last_js);
    fprintf(f, ",\"fav_js\":[");
    for (int i = 0; i < s->fav_count; i++) {
        if (i > 0) fputc(',', f);
        write_json_str(f, s->fav_js[i]);
    }
    int ok = fprintf(f, "],\"skip_disclaimer\":%s,\"ui_mode\":%d}\n",
                     s->skip_disclaimer ? "true" : "false", s->ui_mode == 1 ? 1 : 0);
    fclose(f);
    return ok > 0;
}

unsigned short settings_load_port(void) {
    Seed7Settings s;
    settings_load_all(&s);
    return s.port;
}

bool settings_save_port(unsigned short port) {
    if (port == 0) return false;
    Seed7Settings s;
    settings_load_all(&s);
    s.port = port;
    return settings_save_all(&s);
}

int settings_load_ap_channel(void) {
    Seed7Settings s;
    settings_load_all(&s);
    return s.ap_channel;
}

bool settings_save_ap_channel(int channel) {
    Seed7Settings s;
    settings_load_all(&s);
    s.ap_channel = sanitize_channel(channel);
    return settings_save_all(&s);
}

void settings_load_last_js(char *out, size_t outsz) {
    if (!out || outsz == 0) return;
    out[0] = '\0';
    Seed7Settings s;
    settings_load_all(&s);
    snprintf(out, outsz, "%s", s.last_js);
}

bool settings_save_last_js(const char *name) {
    if (!name || !*name) return false;
    Seed7Settings s;
    settings_load_all(&s);
    snprintf(s.last_js, sizeof(s.last_js), "%s", name);
    return settings_save_all(&s);
}

bool settings_is_fav_js(const char *name) {
    if (!name || !*name) return false;
    Seed7Settings s;
    settings_load_all(&s);
    for (int i = 0; i < s.fav_count; i++) {
        if (strcasecmp(s.fav_js[i], name) == 0) return true;
    }
    return false;
}

bool settings_toggle_fav_js(const char *name) {
    if (!name || !*name) return false;
    Seed7Settings s;
    settings_load_all(&s);
    for (int i = 0; i < s.fav_count; i++) {
        if (strcasecmp(s.fav_js[i], name) == 0) {
            for (int j = i + 1; j < s.fav_count; j++)
                memcpy(s.fav_js[j - 1], s.fav_js[j], sizeof(s.fav_js[0]));
            s.fav_count--;
            settings_save_all(&s);
            return false;
        }
    }
    if (s.fav_count < SEED7_MAX_FAVS) {
        snprintf(s.fav_js[s.fav_count], sizeof(s.fav_js[0]), "%s", name);
        s.fav_count++;
    } else {
        for (int j = 1; j < SEED7_MAX_FAVS; j++)
            memcpy(s.fav_js[j - 1], s.fav_js[j], sizeof(s.fav_js[0]));
        snprintf(s.fav_js[SEED7_MAX_FAVS - 1], sizeof(s.fav_js[0]), "%s", name);
    }
    settings_save_all(&s);
    return true;
}

bool settings_load_skip_disclaimer(void) {
    Seed7Settings s;
    settings_load_all(&s);
    return s.skip_disclaimer;
}

bool settings_save_skip_disclaimer(bool skip) {
    Seed7Settings s;
    settings_load_all(&s);
    s.skip_disclaimer = skip;
    return settings_save_all(&s);
}

int settings_load_ui_mode(void) {
    Seed7Settings s;
    settings_load_all(&s);
    return s.ui_mode == 1 ? 1 : 0;
}

bool settings_save_ui_mode(int mode) {
    Seed7Settings s;
    settings_load_all(&s);
    s.ui_mode = (mode == 1) ? 1 : 0;
    return settings_save_all(&s);
}
