#include "preload.h"

#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "preload_data.h"

#ifndef PATH_MAX
#define PATH_MAX 1024
#endif

static void write_if_missing(const char *name, const unsigned char *data, size_t len) {
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, name) >= (int)sizeof(path)) return;
    struct stat st;
    if (stat(path, &st) == 0 && st.st_size == (off_t)len) return;
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(data, 1, len, f);
    fclose(f);
}

/* Remove files from older builds that are no longer shipped. */
static void remove_legacy(const char *name) {
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", SEED7_DIR, name) < (int)sizeof(path)) unlink(path);
}

void preload_payloads(void) {
    mkdir(SEED7_DIR, 0777);
    /* Older builds' names, removed so only the current files remain. */
    remove_legacy("hello.Seed7");
    remove_legacy("remotejsloader-persist.Seed7");
    remove_legacy("civswitch-kaihen-persist.Seed7");
    remove_legacy("civswitch-kaihen-persist-20261201.Seed7");
    remove_legacy("civswitch-kaihen-persist-20261128.Seed7");
    remove_legacy("civswitch-kaihen-start-20261201.Seed7");
    remove_legacy("civswitch-kaihen-start-20261128.Seed7");
    remove_legacy("civswitch-tutorial.md");
    remove_legacy("civ7-remotejs-tutorial.md");
    remove_legacy("seedsow-artemis-tutorial.md");
    remove_legacy("Seedsow-KaiHEN-Artemis.Seed7");
    write_if_missing("CIV7-RemoteJSLoader.Seed7", seed7_preload_remote_js, seed7_preload_remote_js_len);
    write_if_missing("CIV7-Reach-Chat-Input.Seed7", seed7_preload_reach_chat, seed7_preload_reach_chat_len);
    write_if_missing("Seedsow-KaiHEN-Artemis-20261128.Seed7", seed7_preload_seedsow_artemis, seed7_preload_seedsow_artemis_len);
    write_if_missing("CIV7-RemoteJs-tutorial.md", seed7_preload_doc_remotejs, seed7_preload_doc_remotejs_len);
    write_if_missing("Seedsow-Artemis-Tutorial.md", seed7_preload_doc_artemis, seed7_preload_doc_artemis_len);
    write_if_missing("90dns-tutorial.md", seed7_preload_doc_90dns, seed7_preload_doc_90dns_len);
    write_if_missing("CIV7-CivSwitch-tutorial.md", seed7_preload_doc_civswitch, seed7_preload_doc_civswitch_len);
    write_if_missing("Upgrade-SW2-Tutorial.md", seed7_preload_doc_upgrade_sw2, seed7_preload_doc_upgrade_sw2_len);
    write_if_missing("CIV7-RemoteJSLoader-persist.Seed7", seed7_preload_rjs_persist, seed7_preload_rjs_persist_len);
    write_if_missing("CIV7-civswitch-kaihen-persist-20261201.Seed7", seed7_preload_kaihen_persist_20261201, seed7_preload_kaihen_persist_20261201_len);
    write_if_missing("CIV7-civswitch-kaihen-persist-20261128.Seed7", seed7_preload_kaihen_persist_20261128, seed7_preload_kaihen_persist_20261128_len);
    write_if_missing("CIV7-civswitch-kaihen-start-20261201.Seed7", seed7_preload_kaihen_start_20261201, seed7_preload_kaihen_start_20261201_len);
    write_if_missing("CIV7-civswitch-kaihen-start-20261128.Seed7", seed7_preload_kaihen_start_20261128, seed7_preload_kaihen_start_20261128_len);
}
