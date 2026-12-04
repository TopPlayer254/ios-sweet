/* SPDX-License-Identifier: MIT */
#pragma once
#include "assets_vfs.h"
enum {G36_ASSET_ADT_OK=0,G36_ASSET_ADT_ARGUMENT,G36_ASSET_ADT_MISSING,G36_ASSET_ADT_SIZE,
 G36_ASSET_ADT_BOUNDS,G36_ASSET_ADT_MAPPING,G36_ASSET_ADT_HASH,G36_ASSET_ADT_REGISTER};
struct g36_asset_adt_receipt {
 uint32_t stage,error,mapped_pages,reserved;
 uint64_t physical,span,bytes,phys_base,mem_size,top_of_kernel_data;
 uint8_t expected_sha[32],observed_sha[32],rollback_evidence_sha[32];
};
/* Read the qualified boot-image ADT properties. The SHA is supplied by that
 * image's delivery contract, not by arbitrary userspace. The capsule remains
 * reserved below topOfKernelData for this boot. No new alias or map is made. */
int ziyi_gpu_assets_register_adt(const struct g36_asset_boot_request*,struct g36_asset_adt_receipt*);
/* Board-supplied, immutable package identity. approve must independently bind
 * this image, pre-exec phase, retained RAM lifetime, current root and approved
 * create-only rollback evidence. Hash presence by itself grants no authority.
 * The callback and cookie must remain valid through any explicit rollback. */
struct g36_asset_delivery_policy {
 uint8_t capsule_sha[32],asset_id[32],rollback_evidence_sha[32];
 void*cookie;
 int(*approve)(void*,const struct g36_asset_delivery_policy*);
};
/* Call only immediately before load_init_program(p). Copies the policy into
 * retained storage, binds its pinned SHA to ADT, installs and publishes only
 * when the genuine retained runtime is ready. No default policy exists. */
int ziyi_gpu_assets_deliver_before_init(const struct g36_asset_delivery_policy*);
const struct g36_asset_adt_receipt*ziyi_gpu_assets_adt_receipt(void);
/* Sole board entry called from bsdinit_task immediately before init exec. */
int ziyi_gpu_assets_board_before_init(void);
