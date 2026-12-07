#pragma once

#include <stdbool.h>
#include <switch.h>

#define SW2_CATALOG_MAX_PATH 512

typedef struct {
    u8 content_id[16];
    u64 size;
    char path[SW2_CATALOG_MAX_PATH];
} Sw2CatalogFile;

typedef struct {
    u64 title_id;
    u32 version;
    u8 meta_type;
    u8 attributes;
    u8 packaged_info[56]; /* NcmPackagedContentInfo: sha256[32] + cid[16] + le48_size[6] + type(0) + off(0) */
} Sw2CatalogMeta;

typedef struct {
    Sw2CatalogFile *files;
    size_t file_count;
    size_t file_cap;

    Sw2CatalogMeta *metas;
    size_t meta_count;
    size_t meta_cap;

    bool has_sysupdate;
    u64 sysupdate_id;
    u32 sysupdate_version;
    bool has_exfat;
} Sw2FirmwareCatalog;

/** Initialize empty catalog. */
void Sw2CatalogInit(Sw2FirmwareCatalog *cat);

/** Free catalog allocations. */
void Sw2CatalogFree(Sw2FirmwareCatalog *cat);

/** Scan fw_dir for .nca/.cnmt.nca + .cnmt, hashing meta NCAs for NcmPackagedContentInfo. */
bool Sw2CatalogLoad(Sw2FirmwareCatalog *cat, const char *fw_dir);

/** Find a file entry by 16-byte ContentId. */
const Sw2CatalogFile *Sw2CatalogFindFile(const Sw2FirmwareCatalog *cat, const u8 content_id[16]);

/** Find a meta entry by (title_id, version, meta_type), falling back to unique (title_id, meta_type). */
const Sw2CatalogMeta *Sw2CatalogFindMeta(const Sw2FirmwareCatalog *cat, u64 title_id, u32 version, u8 meta_type);
