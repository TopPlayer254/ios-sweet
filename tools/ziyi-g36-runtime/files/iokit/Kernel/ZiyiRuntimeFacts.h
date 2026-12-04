/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Pinned board facts, supplied independently of this runtime implementation.
 * No donor A642L/A740 values are substituted. Readback compatibility is checked
 * against the already programmed G24 NC-mode/trap cohort before acceptance. */
struct zrb_device_facts {
 uint32_t chip_id,gmem_bytes;
 uint64_t gmem_base,uche_trap_base;
 uint32_t highest_bank_bit,ubwc_swizzle,macrotile_mode,ubwc_version;
};
int ziyi_gpu_runtime_set_device_info(const struct zrb_device_facts *);
#ifdef __cplusplus
}
#endif
