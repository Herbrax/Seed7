#pragma once

#include <stdbool.h>

typedef struct {
    char name[128];
    char title[128];
    char desc[256];
    int types;   /* bitmask of SEED7_TYPE_* */
    int lines;
    bool header;
    long long size;
} Seed7Entry;

int seed7_list(Seed7Entry *out, int max);
