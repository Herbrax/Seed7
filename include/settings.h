#pragma once

#include <stdbool.h>

#define SEED7_DEFAULT_PORT 4267
#define SEED7_SETTINGS_PATH "sdmc:/switch/Seed7/settings.json"

unsigned short settings_load_port(void);
bool settings_save_port(unsigned short port);
