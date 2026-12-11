/* SPDX-License-Identifier: MIT */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define G36_ASSET_MAX_ENTRIES 512u
#define G36_ASSET_MAX_BYTES (128u*1024u*1024u)
#define G36_ASSET_ENTRY_BYTES 320u
#define G36_ASSET_HEADER_BYTES 128u
#define G36_REGISTRAR_PATH "/usr/libexec/ziyi-gpu-buddy-register-20261211"
#define G36_REGISTRATION_JOB_PATH "/System/Library/LaunchDaemons/org.ziyi.gpu-buddy-register-20261211.plist"
enum {G36_ASSET_DIR=1,G36_ASSET_FILE=2,G36_ASSET_COMMIT=3};
enum {G36_ASSET_NO_MARKER=0,G36_ASSET_VERSIONED_MARKER=1,G36_ASSET_LEGACY_MARKER=2,G36_ASSET_DIAGNOSTIC_MARKER=3};
enum {G36_ASSET_OK=0,G36_ASSET_ARGUMENT,G36_ASSET_HASH,G36_ASSET_WIRE,G36_ASSET_PATH,
 G36_ASSET_COLLISION,G36_ASSET_ORDER,G36_ASSET_NATIVE,G36_ASSET_OWNER,G36_ASSET_JOURNAL};
enum {G36_ASSET_NEW=0,G36_ASSET_VALIDATED,G36_ASSET_PREFLIGHT,G36_ASSET_INSTALLING,
 G36_ASSET_READY,G36_ASSET_ROLLING_BACK,G36_ASSET_ROLLED_BACK,
 G36_ASSET_REUSED=7,G36_ASSET_VERIFYING=8,G36_ASSET_REFUSED=15};
struct g36_asset_entry {const char*path;const uint8_t*data;const uint8_t*sha;uint64_t bytes;uint32_t kind,mode;};
struct g36_asset_view {
 const uint8_t*blob;size_t bytes;uint32_t count,flags;
 uint8_t asset_id[32],capsule_sha[32];
 char plugin_name[64],bundle_basename[64],app_basename[64],marker_basename[64];
};
struct g36_asset_ledger {
 uint64_t fileid,observed_bytes;
 uint32_t created,snapshot_valid,removed,mode;
 uint8_t observed_sha[32];
};
struct g36_asset_receipt {
 uint32_t state,failed_state,error,native_error,entry,created,verified,removed,count;
 uint8_t asset_id[32],capsule_sha[32];
 char plugin_name[64],bundle_basename[64],app_basename[64];
 struct g36_asset_ledger journal[G36_ASSET_MAX_ENTRIES];
};
struct g36_asset_io {
 void*ctx;
 /* All callbacks return zero on success. authorize is the trusted board
  * boundary: correct boot phase, checked RAM lifetime and approved backup /
  * rollback evidence. It must never infer permission from these arguments. */
 int(*authorize)(void*,const struct g36_asset_view*);
 int(*absent)(void*,const struct g36_asset_entry*);
 /* These operations create exclusively, fsync, reopen, hash and bind the
  * actual created CNID. They never alter an existing inode or remove on error.
  * A verified partial snapshot may be retained for explicit exact rollback. */
 int(*create_verify)(void*,const struct g36_asset_entry*,struct g36_asset_ledger*);
 int(*remove_unchanged)(void*,const struct g36_asset_entry*,struct g36_asset_ledger*);
};
int g36_assets_validate(const void*,size_t,const uint8_t[32],struct g36_asset_view*);
int g36_assets_entry(const struct g36_asset_view*,unsigned,struct g36_asset_entry*);
int g36_assets_install(const void*,size_t,const uint8_t[32],const struct g36_asset_io*,struct g36_asset_receipt*);
int g36_assets_rollback(const void*,size_t,const uint8_t[32],const struct g36_asset_io*,struct g36_asset_receipt*);
