/* SPDX-License-Identifier: MIT */
#pragma once
#include "assets.h"
struct g36_asset_boot_request {
 const void*blob;size_t bytes;uint8_t capsule_sha[32],rollback_evidence_sha[32];void*cookie;
 /* Return zero only after the board binds the approved package, retained RAM,
  * pre-PID1 phase, current root and verified rollback evidence. Nonzero means
  * no persistent mutation is allowed. A nonzero hash alone is not approval. */
 int(*authorize)(void*);
 /* Publish the genuine ready runtime with the returned bounded plugin stem.
  * Called only after complete VFS verification. No absolute-path discovery
  * support is assumed. Never publish fake Metal/device capabilities. */
 int(*publish)(void*,const struct g36_asset_receipt*);
};
int ziyi_gpu_assets_register(const struct g36_asset_boot_request*);
/* Original pre-init HFS root identity, including device vnode/rootdev match. */
int ziyi_gpu_assets_current_root_valid(void);
/* Call immediately BEFORE the original load_init_program(p), not after exec.
 * The original launchd path is left intact on success and on refusal. */
int ziyi_gpu_assets_before_init(void);
const struct g36_asset_receipt*ziyi_gpu_assets_receipt(void);
/* Explicit same-boot rollback only; requires the retained RAM journal and a
 * valid board pre-PID1 authorize callback. Never invoked automatically. */
int ziyi_gpu_assets_rollback_before_init(void);
