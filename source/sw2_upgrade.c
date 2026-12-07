#include "sw2_upgrade.h"
#include "sw2_common.h"
#include "sw2_catalog.h"
#include "sw2_keys.h"
#include "sw2_lcs.h"
#include "sw2_nim.h"

#include "app.h"
#include "httpd.h"
#include "ldn_route.h"
#include "settings.h"
#include "switch_init.h"

#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SW2_DIR            "sdmc:/switch/Seed7/localupdate"
#define SW2_FW_ROOT        SW2_DIR "/firmwares"
#define SW2_LOG_PATH       SW2_DIR "/sw2_upgrade.log"

#define QLAUNCH_LOCAL_COMM_ID 0x0100000000001000LL
#define LCS_SCENE_ID          1
#define LCS_COMM_VERSION      1

enum { JOB_NONE = 0, JOB_PREPARE = 1, JOB_RUN = 2 };

typedef struct {
    u64 carrier_title_id;
    u32 carrier_version;
    u64 carrier_size;
    char carrier_display_version[16];
    char nickname[64];
    char fw_dir[512];
    bool fw_dir_explicit;
    int has_exfat_override;
    u8 variation_id;
    u8 group_id;
    bool auto_start;
} Sw2Config;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_thread_lock = PTHREAD_MUTEX_INITIALIZER;

static char g_log[16384];
static char g_status[192];
static FILE *g_log_file;

static Sw2Config g_cfg;
static Sw2FirmwareCatalog g_cat;
static bool g_cat_loaded;
static NsSystemDeliveryInfo g_delivery;
static u8 g_hmac_key[32];
static u8 g_lcs_pass[16];
static atomic_bool g_ready;

static atomic_int g_phase = SW2_PHASE_IDLE;
static atomic_bool g_stop_requested;
static atomic_bool g_cancel_flag;
static atomic_bool g_auto_start;
static atomic_uint g_verify_done;
static atomic_uint g_verify_total;
static atomic_ullong g_verify_bytes;
static atomic_ullong g_verify_total_bytes;

static pthread_t g_thread;
static bool g_thread_valid;
static int g_thread_action;

static char g_fw_names[SW2_MAX_FW_DIRS][96];
static char g_fw_paths[SW2_MAX_FW_DIRS][320];
static Sw2FwProbe g_fw_probe_arr[SW2_MAX_FW_DIRS];
static int g_fw_count;
static int g_fw_sel;
static char g_fw_display[96];
static bool g_album_ok;
static bool g_keys_ok;
static char g_keys_msg[128];

static Sw2LcsState g_lcs;
static Sw2NimState g_nim;
static atomic_bool g_lcs_started;
static atomic_bool g_nim_started;

/* ------------------------------------------------------------------ log */

void sw2_log_reset(void) {
    pthread_mutex_lock(&g_lock);
    g_log[0] = '\0';
    pthread_mutex_unlock(&g_lock);
}

void sw2_log(const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&g_lock);
    size_t len = strlen(g_log);
    size_t tlen = strlen(tmp);
    if (tlen + 2 > sizeof(g_log)) tlen = sizeof(g_log) - 2;
    if (len + tlen + 2 > sizeof(g_log)) {
        size_t drop = len + tlen + 2 - sizeof(g_log);
        if (drop > len) drop = len;
        memmove(g_log, g_log + drop, len - drop + 1);
        len -= drop;
    }
    memcpy(g_log + len, tmp, tlen);
    len += tlen;
    g_log[len++] = '\n';
    g_log[len] = '\0';
    if (g_log_file) {
        fputs(tmp, g_log_file);
        fputc('\n', g_log_file);
        fflush(g_log_file);
    }
    pthread_mutex_unlock(&g_lock);
}

static void set_status(const char *fmt, ...) {
    char tmp[sizeof(g_status)];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&g_lock);
    snprintf(g_status, sizeof(g_status), "%s", tmp);
    pthread_mutex_unlock(&g_lock);
    sw2_log("%s", tmp);
}

void sw2_verify_progress(unsigned int done, unsigned int total,
                         unsigned long long bytes, unsigned long long total_bytes) {
    atomic_store(&g_verify_done, done);
    atomic_store(&g_verify_total, total);
    atomic_store(&g_verify_bytes, bytes);
    atomic_store(&g_verify_total_bytes, total_bytes);
}

bool sw2_cancel_requested(void) {
    return atomic_load(&g_cancel_flag);
}

/* --------------------------------------------------------------- config */

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static void config_defaults(Sw2Config *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->carrier_title_id = 0x0100152000022000ULL;
    cfg->carrier_version = 0x40000u;
    cfg->carrier_size = 0x0000000122189000ULL;
    snprintf(cfg->carrier_display_version, sizeof(cfg->carrier_display_version), "4.0.1");
    snprintf(cfg->nickname, sizeof(cfg->nickname), "Seed7");
    cfg->fw_dir[0] = '\0';
    cfg->fw_dir_explicit = false;
    cfg->has_exfat_override = -1;
    cfg->variation_id = 12;
    cfg->group_id = 8;
}

static void config_load(Sw2Config *cfg) {
    config_defaults(cfg);

    FILE *f = fopen(SW2_DIR "/config.ini", "r");
    if (!f) return;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *p = trim(line);
        if (*p == '\0' || *p == '#' || *p == ';' || *p == '[') continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = trim(p);
        char *v = trim(eq + 1);
        if (strcmp(k, "carrier_title_id") == 0) {
            cfg->carrier_title_id = strtoull(v, NULL, 0);
        } else if (strcmp(k, "carrier_version") == 0) {
            cfg->carrier_version = (u32)strtoul(v, NULL, 0);
        } else if (strcmp(k, "carrier_size") == 0) {
            cfg->carrier_size = strtoull(v, NULL, 0);
        } else if (strcmp(k, "carrier_display_version") == 0) {
            snprintf(cfg->carrier_display_version, sizeof(cfg->carrier_display_version), "%s", v);
        } else if (strcmp(k, "nickname") == 0) {
            snprintf(cfg->nickname, sizeof(cfg->nickname), "%s", v);
        } else if (strcmp(k, "fw_dir") == 0) {
            if (v[0] != '\0') {
                if (strncmp(v, "sdmc:", 5) == 0 || v[0] == '/') {
                    snprintf(cfg->fw_dir, sizeof(cfg->fw_dir), "%.500s", v);
                } else {
                    snprintf(cfg->fw_dir, sizeof(cfg->fw_dir), "%s/%.240s", SW2_DIR, v);
                }
                cfg->fw_dir_explicit = true;
            }
        } else if (strcmp(k, "has_exfat") == 0) {
            cfg->has_exfat_override = atoi(v) ? 1 : 0;
        } else if (strcmp(k, "variation_id") == 0) {
            cfg->variation_id = (u8)strtoul(v, NULL, 0);
        } else if (strcmp(k, "group_id") == 0) {
            cfg->group_id = (u8)strtoul(v, NULL, 0);
        } else if (strcmp(k, "auto_start") == 0) {
            cfg->auto_start = atoi(v) != 0;
        }
    }
    fclose(f);
}

static bool dir_has_cnmt(const char *path) {
    DIR *d = opendir(path);
    if (!d) return false;
    bool has = false;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *n = ent->d_name;
        size_t len = strlen(n);
        if (len > 5 && strcmp(n + len - 5, ".cnmt") == 0) {
            has = true;
            break;
        }
    }
    closedir(d);
    return has;
}

static const char *base_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static void add_fw_dir(const char *name, const char *path) {
    if (g_fw_count >= SW2_MAX_FW_DIRS) return;
    snprintf(g_fw_names[g_fw_count], sizeof(g_fw_names[0]), "%s", name);
    snprintf(g_fw_paths[g_fw_count], sizeof(g_fw_paths[0]), "%s", path);
    g_fw_count++;
}

static void scan_firmware_dirs(void) {    g_fw_count = 0;
    g_fw_sel = 0;

    if (g_cfg.fw_dir_explicit && g_cfg.fw_dir[0]) {
        add_fw_dir(base_name(g_cfg.fw_dir), g_cfg.fw_dir);
        return;
    }

    DIR *d = opendir(SW2_FW_ROOT);
    if (!d) return;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && g_fw_count < SW2_MAX_FW_DIRS) {
        const char *n = ent->d_name;
        if (n[0] == '.' || strlen(n) > 200) continue;
        char cand[540];
        snprintf(cand, sizeof(cand), "%s/%s", SW2_FW_ROOT, n);
        struct stat st;
        if (stat(cand, &st) == 0 && S_ISDIR(st.st_mode) && dir_has_cnmt(cand)) {
            add_fw_dir(n, cand);
        }
    }
    closedir(d);

    for (int i = 0; i < g_fw_count; i++) {
        for (int j = i + 1; j < g_fw_count; j++) {
            if (strcmp(g_fw_names[i], g_fw_names[j]) > 0) {
                char tn[96], tp[320];
                snprintf(tn, sizeof(tn), "%s", g_fw_names[i]);
                snprintf(tp, sizeof(tp), "%s", g_fw_paths[i]);
                snprintf(g_fw_names[i], sizeof(g_fw_names[i]), "%s", g_fw_names[j]);
                snprintf(g_fw_paths[i], sizeof(g_fw_paths[i]), "%s", g_fw_paths[j]);
                snprintf(g_fw_names[j], sizeof(g_fw_names[j]), "%s", tn);
                snprintf(g_fw_paths[j], sizeof(g_fw_paths[j]), "%s", tp);
            }
        }
    }
}

/* ------------------------------------------------------- preflight probe */

static u32 ReadLe32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u64 ReadLe64(const u8 *p) {
    return (u64)ReadLe32(p) | ((u64)ReadLe32(p + 4) << 32);
}

/* Cheap, hash-free look at a firmware folder: how many NCAs/metas it has and
 * whether a SystemUpdate .cnmt (meta type 3) is present. */
static bool probe_fw_dir(const char *path, Sw2FwProbe *out) {
    memset(out, 0, sizeof(*out));
    DIR *d = opendir(path);
    if (!d) return false;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *n = ent->d_name;
        size_t len = strlen(n);
        if (n[0] == '.') continue;

        if (len > 9 && strcmp(n + len - 9, ".cnmt.nca") == 0) {
            out->ncas++;
        } else if (len > 4 && strcmp(n + len - 4, ".nca") == 0) {
            out->ncas++;
            out->content_ncas++;
        } else if (len > 5 && strcmp(n + len - 5, ".cnmt") == 0) {
            out->metas++;
            char full[SW2_CATALOG_MAX_PATH];
            if (snprintf(full, sizeof(full), "%s/%s", path, n) < (int)sizeof(full)) {
                FILE *f = fopen(full, "rb");
                if (f) {
                    u8 hdr[0x20];
                    if (fread(hdr, 1, sizeof(hdr), f) == sizeof(hdr)) {
                        u64 tid = ReadLe64(hdr + 0x00);
                        u8 mtype = hdr[0x0C];
                        u8 attr = hdr[0x14];
                        if (mtype == 3) out->has_sysupdate = true;
                        if (tid == 0x040000000000081BULL || (mtype == 4 && (attr & 1))) {
                            out->has_exfat = true;
                        }
                    }
                    fclose(f);
                }
            }
        }
    }
    closedir(d);
    return true;
}

static void probe_all_firmware(void) {
    for (int i = 0; i < g_fw_count; i++) {
        probe_fw_dir(g_fw_paths[i], &g_fw_probe_arr[i]);
    }
    for (int i = g_fw_count; i < SW2_MAX_FW_DIRS; i++) {
        memset(&g_fw_probe_arr[i], 0, sizeof(g_fw_probe_arr[i]));
    }
}

void sw2_upgrade_refresh(void) {
    if (atomic_load(&g_phase) != SW2_PHASE_IDLE) return;

    g_keys_ok = Sw2KeysProbe(SW2_DIR, g_keys_msg, sizeof(g_keys_msg));
    scan_firmware_dirs();
    probe_all_firmware();

    if (g_fw_count == 0) {
        set_status("No firmware folder in %s", SW2_FW_ROOT);
        sw2_log("Copy the Switch 2 23.0.1 firmware folder (.cnmt + .cnmt.nca + .nca)");
        sw2_log("into %s/<NAME>/ and prod.keys into %s/prod.keys.", SW2_FW_ROOT, SW2_DIR);
    } else if (!g_keys_ok) {
        set_status("%s", g_keys_msg);
    } else {
        set_status("%d firmware folder%s ready to check", g_fw_count,
                   g_fw_count == 1 ? "" : "s");
    }
}

/* ------------------------------------------------------------ delivery info */

static bool build_delivery_info(const Sw2FirmwareCatalog *cat, NsSystemDeliveryInfo *out) {
    memset(out, 0, sizeof(*out));

    if (!Sw2KeysHmacKey(g_hmac_key, SW2_DIR)) {
        sw2_log("Missing Switch 1 prod.keys (needed to extract the HMAC key from ns)!");
        sw2_log("Copy your Switch 1 prod.keys to %s/prod.keys.", SW2_DIR);
        return false;
    }

    u8 use_exfat = (g_cfg.has_exfat_override >= 0) ? (u8)g_cfg.has_exfat_override
                                                   : (cat->has_exfat ? 1u : 0u);
    out->data.system_delivery_protocol_version = 1;
    out->data.application_delivery_protocol_version = 1;
    out->data.has_exfat = use_exfat;
    out->data.system_update_version = cat->sysupdate_version;
    out->data.old_system_update_id = 0x0100000000000816ULL;
    out->data.firmware_variation_id = g_cfg.variation_id;
    out->data.updatable_firmware_group_id = g_cfg.group_id;
    out->data.platform_region = 0;
    out->data.system_delivery_info_platform = 1; /* Ounce / Switch 2 */
    out->data.system_update_id_flag = 1;
    out->data.system_update_id = cat->sysupdate_id;

    _Static_assert(sizeof(out->data) == 0xE0, "NsSystemDeliveryInfo::data must be 0xE0 bytes");
    hmacSha256CalculateMac(out->hmac, g_hmac_key, sizeof(g_hmac_key), &out->data, sizeof(out->data));

    sw2_log("Built & signed DeliveryInfo: ver=0x%08x sysup=0x%016llx var=%u grp=%u plat=%u has_exfat=%u",
            out->data.system_update_version,
            (unsigned long long)out->data.system_update_id,
            out->data.firmware_variation_id,
            out->data.updatable_firmware_group_id,
            out->data.system_delivery_info_platform,
            out->data.has_exfat);
    return true;
}

/* --------------------------------------------------------------- workers */

static void *worker_fn(void *arg) {
    (void)arg;
    int action = g_thread_action;

    if (action == JOB_PREPARE) {
        set_status("Checking firmware integrity...");
        atomic_store(&g_verify_done, 0);
        atomic_store(&g_verify_total, 0);
        atomic_store(&g_verify_bytes, 0);
        atomic_store(&g_verify_total_bytes, 0);

        if (g_cat_loaded) {
            Sw2CatalogFree(&g_cat);
            g_cat_loaded = false;
        }
        Sw2CatalogInit(&g_cat);
        atomic_store(&g_ready, false);

        if (!Sw2CatalogLoad(&g_cat, g_cfg.fw_dir)) {
            if (sw2_cancel_requested()) {
                set_status("Firmware check cancelled");
                atomic_store(&g_phase, SW2_PHASE_IDLE);
            } else {
                set_status("Firmware check failed - see the log");
                atomic_store(&g_phase, SW2_PHASE_ERROR);
            }
            return NULL;
        }
        g_cat_loaded = true;
        if (sw2_cancel_requested()) {
            set_status("Firmware check cancelled");
            atomic_store(&g_phase, SW2_PHASE_IDLE);
            return NULL;
        }

        set_status("Extracting Switch 1 keys from prod.keys...");
        if (!Sw2KeysLcsPassphrase(g_lcs_pass, SW2_DIR)) {
            set_status("prod.keys is missing or unusable (LCS passphrase)");
            atomic_store(&g_phase, SW2_PHASE_ERROR);
            return NULL;
        }
        if (sw2_cancel_requested()) {
            set_status("Firmware check cancelled");
            atomic_store(&g_phase, SW2_PHASE_IDLE);
            return NULL;
        }
        if (!build_delivery_info(&g_cat, &g_delivery)) {
            set_status("prod.keys is missing or unusable (HMAC key)");
            atomic_store(&g_phase, SW2_PHASE_ERROR);
            return NULL;
        }

        snprintf(g_fw_display, sizeof(g_fw_display), "%s", base_name(g_cfg.fw_dir));
        atomic_store(&g_ready, true);
        set_status("Firmware verified - ready to serve");
        atomic_store(&g_phase, SW2_PHASE_READY);
        return NULL;
    }

    if (action != JOB_RUN) return NULL;

    bool ok = false;
    bool completed = false;
    bool inited = false, ap_open = false, net_created = false;
    bool saw_client = false;
    u8 adv[256];
    u32 session_token = (u32)(armGetSystemTick() & 0xffffffffu);

    if (!atomic_load(&g_ready)) {
        set_status("Verify the firmware first");
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        return NULL;
    }
    if (!sw2_album_mode_ok()) {
        set_status("Launch Seed7 from the Album (Applet mode) to use LDN");
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        return NULL;
    }

    /* LDN is exclusive: let a pending Civ 7 LDN teardown finish first. */
    for (int i = 0; i < 200 && !atomic_load(&g_stop_requested) &&
                    (ldn_route_active() || ldn_route_stopping()); i++) {
        svcSleepThread(50000000ull);
    }
    if (atomic_load(&g_stop_requested)) goto cleanup;

    /* LDN and the web server do not share the radio: park MHD while the
     * access point is live, then bring it back after teardown. */
    httpd_stop();
    if (atomic_load(&g_stop_requested)) goto cleanup;

    set_status("Starting LDN access point...");

    Result rc_ldn = ldnInitialize(LdnServiceType_System);
    if (R_SUCCEEDED(rc_ldn)) {
        sw2_log("ldnInitialize(System): rc=0x0");
    } else {
        sw2_log("ldnInitialize(System)=0x%x -> fallback User", rc_ldn);
        rc_ldn = ldnInitialize(LdnServiceType_User);
        sw2_log("ldnInitialize(User): rc=0x%x", rc_ldn);
    }
    if (R_FAILED(rc_ldn)) {
        set_status("LDN unavailable (0x%x)", rc_ldn);
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        goto cleanup;
    }
    inited = true;

    Result prc = ldnSetProtocol(LdnProtocol_NX);
    sw2_log("ldnSetProtocol(1 / NX): rc=0x%x", prc);
    Result omrc = ldnSetOperationMode(LdnOperationMode_HighSpeed);
    sw2_log("ldnSetOperationMode(HighSpeed): rc=0x%x", omrc);

    Result rc = ldnOpenAccessPoint();
    sw2_log("ldnOpenAccessPoint: rc=0x%x", rc);
    if (R_FAILED(rc)) {
        set_status("Could not open the LDN access point (0x%x)", rc);
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        goto cleanup;
    }
    ap_open = true;

    Sw2LcsBuildAdvertiseData(adv, g_cfg.nickname, session_token,
                             true, 1, 8, 0,
                             true, g_cfg.carrier_title_id, 0, g_cfg.carrier_display_version);
    rc = ldnSetAdvertiseData(adv, sizeof(adv));
    sw2_log("ldnSetAdvertiseData(pre-create 256B): rc=0x%x", rc);

    LdnSecurityConfig sec_cfg = {0};
    sec_cfg.security_mode = LdnSecurityMode_Product;
    sec_cfg.passphrase_size = sizeof(g_lcs_pass);
    memcpy(sec_cfg.passphrase, g_lcs_pass, sizeof(g_lcs_pass));

    LdnUserConfig user_cfg = {0};
    snprintf(user_cfg.user_name, sizeof(user_cfg.user_name), "LcsHost");

    LdnNetworkConfig net_cfg = {0};
    net_cfg.intent_id.local_communication_id = QLAUNCH_LOCAL_COMM_ID;
    net_cfg.intent_id.scene_id = LCS_SCENE_ID;
    net_cfg.node_count_max = 8;
    net_cfg.local_communication_version = LCS_COMM_VERSION;

    rc = ldnCreateNetwork(&sec_cfg, &user_cfg, &net_cfg);
    sw2_log("ldnCreateNetwork(comm=0x%016llx, scene=%d): rc=0x%x",
            (unsigned long long)QLAUNCH_LOCAL_COMM_ID, LCS_SCENE_ID, rc);
    if (R_FAILED(rc)) {
        if (rc == 0xc2cb) {
            sw2_log("Hint: 0xc2cb = NACP LocalCommunicationId mismatch (Title Override mode).");
            sw2_log("Launch Seed7 from the ALBUM (Applet Mode), not R+Game!");
            set_status("Album (Applet) mode is required for LDN");
        } else {
            set_status("Could not create the LDN network (0x%x)", rc);
        }
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        goto cleanup;
    }
    net_created = true;

    Sw2LcsBuildAdvertiseData(adv, g_cfg.nickname, session_token,
                             true, 1, 8, 0,
                             true, g_cfg.carrier_title_id, g_cfg.carrier_size,
                             g_cfg.carrier_display_version);
    rc = ldnSetAdvertiseData(adv, sizeof(adv));
    sw2_log("ldnSetAdvertiseData(256B, carrier=0x%016llx, disp='%s'): rc=0x%x",
            (unsigned long long)g_cfg.carrier_title_id, g_cfg.carrier_display_version, rc);

    LdnNetworkInfo ni = {0};
    rc = ldnGetNetworkInfo(&ni);
    u32 host_ip = ni.nodes[0].ip_addr.addr;
    sw2_log("ldnGetNetworkInfo: rc=0x%x", rc);
    sw2_log("LDN AP live: host IP=%u.%u.%u.%u (platform=%u, ch=%d, ssid='%s')",
            (host_ip >> 24) & 0xffu, (host_ip >> 16) & 0xffu,
            (host_ip >> 8) & 0xffu, host_ip & 0xffu,
            ni.nodes[0].platform, ni.common.channel, ni.common.ssid.str);
    if (R_FAILED(rc) || host_ip == 0) {
        set_status("Could not read the LDN host address (0x%x)", rc);
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        goto cleanup;
    }

    if (!Sw2NimServerStart(&g_nim, &g_cat, true)) {
        set_status("Could not start the content server");
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        goto cleanup;
    }
    atomic_store(&g_nim_started, true);

    if (!Sw2LcsServerStart(&g_lcs, host_ip, &g_delivery, g_cfg.nickname,
                           atomic_load(&g_auto_start))) {
        set_status("Could not start the lobby server");
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        goto cleanup;
    }
    atomic_store(&g_lcs_started, true);

    set_status("LDN lobby live - waiting for the Switch 2");
    atomic_store(&g_phase, SW2_PHASE_SERVING);
    ok = true;

    bool adv_updated_join = false;
    bool adv_updated_xfer = false;
    unsigned long long last_bytes = 0;
    u8 last_node_count = ni.node_count ? ni.node_count : 1;
    u32 loop_ticks = 0;

    while (!atomic_load(&g_stop_requested) && ok) {
        if (atomic_load(&g_lcs_started)) {
            if (atomic_load(&g_lcs.client_joined) && !adv_updated_join) {
                adv_updated_join = true;
                Sw2LcsBuildAdvertiseData(adv, g_cfg.nickname, session_token,
                                         true, 2, 8, 0,
                                         true, g_cfg.carrier_title_id, g_cfg.carrier_size,
                                         g_cfg.carrier_display_version);
                ldnSetAdvertiseData(adv, sizeof(adv));
            }
            if (adv_updated_join && !atomic_load(&g_lcs.client_joined)) {
                adv_updated_join = false;
                adv_updated_xfer = false;
                Sw2LcsBuildAdvertiseData(adv, g_cfg.nickname, session_token,
                                         true, 1, 8, 0,
                                         true, g_cfg.carrier_title_id, g_cfg.carrier_size,
                                         g_cfg.carrier_display_version);
                ldnSetAdvertiseData(adv, sizeof(adv));
            }
            if (atomic_load(&g_lcs.trigger_sent) && !adv_updated_xfer) {
                adv_updated_xfer = true;
                Sw2LcsBuildAdvertiseData(adv, g_cfg.nickname, session_token,
                                         false, 2, 8, 2,
                                         true, g_cfg.carrier_title_id, g_cfg.carrier_size,
                                         g_cfg.carrier_display_version);
                ldnSetAdvertiseData(adv, sizeof(adv));
            }
        }

        if (atomic_load(&g_nim_started)) {
            if (atomic_load(&g_nim.client_connected)) saw_client = true;

            unsigned long long cur_b = atomic_load(&g_nim.bytes_streamed);
            unsigned long long tot_b = atomic_load(&g_nim.total_reported);
            if (cur_b != last_bytes && tot_b > 0 &&
                (cur_b - last_bytes) >= (16ULL * 1024ULL * 1024ULL)) {
                last_bytes = cur_b;
                sw2_log("Progress: %.1f / %.1f MB (%.1f%%)",
                        cur_b / (1024.0 * 1024.0), tot_b / (1024.0 * 1024.0),
                        (100.0 * (double)cur_b) / (double)tot_b);
            }

            if (saw_client && !atomic_load(&g_nim.client_connected) &&
                atomic_load(&g_nim.content_served) > 0 &&
                (atomic_load(&g_nim.client_exited) || atomic_load(&g_lcs.client_done))) {
                completed = true;
                break;
            }
            if (atomic_load(&g_nim.client_exited)) {
                completed = true;
                break;
            }
        }

        if ((loop_ticks % 5) == 0) {
            LdnNetworkInfo cur_ni = {0};
            if (R_SUCCEEDED(ldnGetNetworkInfo(&cur_ni)) && cur_ni.node_count != last_node_count) {
                sw2_log("LDN node_count changed: %u -> %u", last_node_count, cur_ni.node_count);
                for (u8 i = 0; i < cur_ni.node_count && i < 8; i++) {
                    u32 nip = cur_ni.nodes[i].ip_addr.addr;
                    sw2_log("  node[%u]: ip=%u.%u.%u.%u conn=%u platform=%u name='%s'",
                            i, (nip >> 24) & 0xffu, (nip >> 16) & 0xffu,
                            (nip >> 8) & 0xffu, nip & 0xffu,
                            cur_ni.nodes[i].is_connected,
                            cur_ni.nodes[i].platform,
                            cur_ni.nodes[i].user_name);
                }
                last_node_count = cur_ni.node_count;
            }
        }
        loop_ticks++;

        svcSleepThread(50000000ull);
    }

cleanup:
    if (atomic_load(&g_lcs_started)) {
        Sw2LcsServerStop(&g_lcs);
        atomic_store(&g_lcs_started, false);
    }
    if (atomic_load(&g_nim_started)) {
        Sw2NimServerStop(&g_nim);
        atomic_store(&g_nim_started, false);
    }
    if (net_created) ldnDestroyNetwork();
    if (ap_open) ldnCloseAccessPoint();
    if (inited) ldnExit();

    char ip[64];
    local_ip(ip, sizeof(ip));
    app_set_ip(ip);
    if (!httpd_running()) httpd_start(settings_load_port());

    if (completed) {
        set_status("Switch 2 finished the transfer - it will reboot to install");
        atomic_store(&g_phase, SW2_PHASE_DONE);
    } else if (ok) {
        set_status("Stopped - Wi-Fi reconnecting");
        atomic_store(&g_phase, atomic_load(&g_ready) ? SW2_PHASE_READY : SW2_PHASE_IDLE);
    }
    /* On error the phase was already set by the failing step. */
    return NULL;
}

static bool spawn_job(int action) {
    pthread_mutex_lock(&g_thread_lock);
    if (g_thread_valid) {
        pthread_join(g_thread, NULL);
        g_thread_valid = false;
    }
    g_thread_action = action;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    int rc = pthread_create(&g_thread, &attr, worker_fn, NULL);
    pthread_attr_destroy(&attr);
    if (rc == 0) {
        g_thread_valid = true;
        pthread_mutex_unlock(&g_thread_lock);
        return true;
    }
    pthread_mutex_unlock(&g_thread_lock);
    return false;
}

/* ------------------------------------------------------------- public API */

void sw2_upgrade_init(void) {
    pthread_mutex_lock(&g_lock);
    g_log[0] = '\0';
    snprintf(g_status, sizeof(g_status), "Reading firmware folder...");
    pthread_mutex_unlock(&g_lock);

    atomic_init(&g_phase, SW2_PHASE_IDLE);
    atomic_init(&g_stop_requested, false);
    atomic_init(&g_cancel_flag, false);
    atomic_init(&g_auto_start, false);
    atomic_init(&g_ready, false);
    atomic_init(&g_lcs_started, false);
    atomic_init(&g_nim_started, false);
    atomic_init(&g_verify_done, 0);
    atomic_init(&g_verify_total, 0);
    atomic_init(&g_verify_bytes, 0);
    atomic_init(&g_verify_total_bytes, 0);

    mkdir(SW2_DIR, 0777);
    mkdir(SW2_FW_ROOT, 0777);

    g_log_file = fopen(SW2_LOG_PATH, "a");
    if (g_log_file) {
        fprintf(g_log_file, "\n=== Seed7 SW2 upgrade session start ===\n");
        fflush(g_log_file);
    }

    config_load(&g_cfg);
    atomic_store(&g_auto_start, g_cfg.auto_start);

    AppletType at = appletGetAppletType();
    g_album_ok = (at != AppletType_Application && at != AppletType_SystemApplication);

    sw2_upgrade_refresh();
}

void sw2_upgrade_shutdown(void) {
    atomic_store(&g_stop_requested, true);
    atomic_store(&g_cancel_flag, true);

    /* The worker owns the LCS/nim lifetimes: it always stops them on its way
     * out, so just join it instead of racing it with a second Stop(). */
    pthread_mutex_lock(&g_thread_lock);
    if (g_thread_valid) {
        pthread_join(g_thread, NULL);
        g_thread_valid = false;
    }
    pthread_mutex_unlock(&g_thread_lock);

    if (g_cat_loaded) {
        Sw2CatalogFree(&g_cat);
        g_cat_loaded = false;
    }
    memset(g_hmac_key, 0, sizeof(g_hmac_key));
    memset(g_lcs_pass, 0, sizeof(g_lcs_pass));

    if (g_log_file) {
        fclose(g_log_file);
        g_log_file = NULL;
    }
}

int sw2_fw_count(void) { return g_fw_count; }

const char *sw2_fw_name(int index) {
    return (index >= 0 && index < g_fw_count) ? g_fw_names[index] : "";
}

int sw2_fw_selected(void) { return g_fw_sel; }

bool sw2_prod_keys_ok(void) { return g_keys_ok; }
const char *sw2_prod_keys_msg(void) { return g_keys_msg; }

bool sw2_fw_probe(int index, Sw2FwProbe *out) {
    if (!out || index < 0 || index >= g_fw_count) return false;
    *out = g_fw_probe_arr[index];
    return true;
}

bool sw2_album_mode_ok(void) { return g_album_ok; }

bool sw2_prepare_async(int index) {
    Sw2Phase ph = sw2_phase();
    if (ph != SW2_PHASE_IDLE && ph != SW2_PHASE_READY &&
        ph != SW2_PHASE_ERROR && ph != SW2_PHASE_DONE) {
        return false;
    }
    if (g_fw_count <= 0) return false;
    if (index < 0 || index >= g_fw_count) index = g_fw_sel;

    Sw2FwProbe probe;
    probe_fw_dir(g_fw_paths[index], &probe);
    g_fw_probe_arr[index] = probe;
    if (!probe.has_sysupdate || probe.content_ncas == 0 ||
        probe.ncas <= probe.content_ncas) {
        set_status("Firmware folder is incomplete (no SystemUpdate .cnmt, meta NCA or content NCAs)");
        atomic_store(&g_ready, false);
        atomic_store(&g_phase, SW2_PHASE_IDLE);
        return false;
    }

    g_keys_ok = Sw2KeysProbe(SW2_DIR, g_keys_msg, sizeof(g_keys_msg));
    if (!g_keys_ok) {
        set_status("%s", g_keys_msg);
        atomic_store(&g_ready, false);
        atomic_store(&g_phase, SW2_PHASE_IDLE);
        return false;
    }

    g_fw_sel = index;
    snprintf(g_cfg.fw_dir, sizeof(g_cfg.fw_dir), "%s", g_fw_paths[index]);

    atomic_store(&g_stop_requested, false);
    atomic_store(&g_cancel_flag, false);
    atomic_store(&g_ready, false);
    snprintf(g_fw_display, sizeof(g_fw_display), "%s", g_fw_names[index]);
    atomic_store(&g_phase, SW2_PHASE_VERIFYING);
    set_status("Checking firmware integrity...");
    if (!spawn_job(JOB_PREPARE)) {
        set_status("Could not start the verification worker");
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        return false;
    }
    return true;
}

bool sw2_start_async(void) {
    Sw2Phase ph = sw2_phase();
    if (!atomic_load(&g_ready) ||
        (ph != SW2_PHASE_READY && ph != SW2_PHASE_DONE && ph != SW2_PHASE_ERROR)) {
        return false;
    }
    if (!sw2_album_mode_ok()) {
        set_status("Launch Seed7 from the Album (Applet mode) to use LDN");
        return false;
    }
    atomic_store(&g_stop_requested, false);
    atomic_store(&g_cancel_flag, false);
    atomic_store(&g_phase, SW2_PHASE_STARTING);
    set_status("Starting LDN lobby...");
    if (!spawn_job(JOB_RUN)) {
        set_status("Could not start the LDN worker");
        atomic_store(&g_phase, SW2_PHASE_ERROR);
        return false;
    }
    return true;
}

void sw2_trigger_update(void) {
    if (!atomic_load(&g_lcs_started)) return;
    Sw2LcsTrigger(&g_lcs);
    set_status("Update triggered - streaming to the Switch 2");
}

void sw2_toggle_auto_start(void) {
    bool now = !atomic_load(&g_auto_start);
    atomic_store(&g_auto_start, now);
    if (atomic_load(&g_lcs_started)) atomic_store(&g_lcs.auto_start, now);
    sw2_log("Auto-start: %s", now ? "ON" : "OFF");
}

bool sw2_auto_start(void) { return atomic_load(&g_auto_start); }

void sw2_stop_async(void) {
    atomic_store(&g_cancel_flag, true);
    atomic_store(&g_stop_requested, true);
    Sw2Phase ph = sw2_phase();
    if (ph == SW2_PHASE_VERIFYING) set_status("Cancelling firmware check...");
    else if (ph == SW2_PHASE_STARTING || ph == SW2_PHASE_SERVING ||
             ph == SW2_PHASE_JOINED || ph == SW2_PHASE_STREAMING) {
        set_status("Stopping LDN...");
    }
}

Sw2Phase sw2_phase(void) {
    Sw2Phase ph = (Sw2Phase)atomic_load(&g_phase);
    if (ph == SW2_PHASE_SERVING && atomic_load(&g_lcs_started)) {
        if (atomic_load(&g_lcs.trigger_sent)) return SW2_PHASE_STREAMING;
        if (atomic_load(&g_lcs.client_joined)) return SW2_PHASE_JOINED;
    }
    return ph;
}

bool sw2_busy(void) {
    Sw2Phase ph = sw2_phase();
    return ph == SW2_PHASE_VERIFYING || ph == SW2_PHASE_STARTING ||
           ph == SW2_PHASE_SERVING || ph == SW2_PHASE_JOINED ||
           ph == SW2_PHASE_STREAMING;
}

void sw2_verify_snapshot(unsigned int *done, unsigned int *total,
                         unsigned long long *bytes, unsigned long long *total_bytes) {
    if (done) *done = atomic_load(&g_verify_done);
    if (total) *total = atomic_load(&g_verify_total);
    if (bytes) *bytes = atomic_load(&g_verify_bytes);
    if (total_bytes) *total_bytes = atomic_load(&g_verify_total_bytes);
}

bool sw2_fw_ok(void) { return atomic_load(&g_ready); }
int sw2_fw_nca_count(void) { return g_cat_loaded ? (int)g_cat.file_count : 0; }
int sw2_fw_meta_count(void) { return g_cat_loaded ? (int)g_cat.meta_count : 0; }
bool sw2_fw_has_exfat(void) { return g_cat_loaded ? g_cat.has_exfat : false; }
unsigned int sw2_fw_version(void) { return g_cat_loaded ? g_cat.sysupdate_version : 0; }
const char *sw2_fw_display(void) { return g_fw_display; }
const char *sw2_carrier_version(void) { return g_cfg.carrier_display_version; }
const char *sw2_nickname(void) { return g_cfg.nickname; }

bool sw2_client_connected(void) {
    return atomic_load(&g_nim_started) ? atomic_load(&g_nim.client_connected) : false;
}

bool sw2_client_joined(void) {
    return atomic_load(&g_lcs_started) ? atomic_load(&g_lcs.client_joined) : false;
}

bool sw2_trigger_sent(void) {
    return atomic_load(&g_lcs_started) ? atomic_load(&g_lcs.trigger_sent) : false;
}

unsigned int sw2_meta_served(void) {
    return atomic_load(&g_nim_started) ? atomic_load(&g_nim.meta_served) : 0;
}

unsigned int sw2_content_served(void) {
    return atomic_load(&g_nim_started) ? atomic_load(&g_nim.content_served) : 0;
}

unsigned long long sw2_bytes(void) {
    return atomic_load(&g_nim_started) ? atomic_load(&g_nim.bytes_streamed) : 0;
}

unsigned long long sw2_total_bytes(void) {
    return atomic_load(&g_nim_started) ? atomic_load(&g_nim.total_reported) : 0;
}

unsigned long long sw2_fw_total_bytes(void) {
    return atomic_load(&g_verify_total_bytes);
}

const char *sw2_status(void) {
    return g_status;
}

const char *sw2_log_text(void) {
    return g_log;
}
