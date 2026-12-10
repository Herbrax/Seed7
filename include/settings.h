#pragma once

#include <stdbool.h>
#include <stddef.h>

#define SEED7_DEFAULT_PORT       4267
#define SEED7_DEFAULT_AP_CHANNEL 1
#define SEED7_MAX_FAVS           16
#define SEED7_SETTINGS_PATH      "sdmc:/switch/Speed7/settings.json"

#ifdef __cplusplus
extern "C" {
#endif

unsigned short settings_load_port(void);
bool           settings_save_port(unsigned short port);

int            settings_load_ap_channel(void);
bool           settings_save_ap_channel(int channel);

void           settings_load_last_js(char *out, size_t outsz);
bool           settings_save_last_js(const char *name);

bool           settings_is_fav_js(const char *name);
bool           settings_toggle_fav_js(const char *name);

bool           settings_load_skip_disclaimer(void);
bool           settings_save_skip_disclaimer(bool skip);

int            settings_load_ui_mode(void);  /* 0 = SpeedUI, 1 = Classic */
bool           settings_save_ui_mode(int mode);

#ifdef __cplusplus
}
#endif
