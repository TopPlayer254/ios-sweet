/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "GPUStatus.h"
#ifdef __cplusplus
extern "C" void ziyi_gpu_diag_mark_assets(void);
#else
void ziyi_gpu_diag_mark_assets(void);
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define ZRB_TABLE_CPU_BYTES 1064960u /* 257 GPU4K tables, rounded to 65 CPU16K pages. */
#define ZRB_VA_START 0x20000000ull
#define ZRB_VA_BYTES 0x20000000ull
#define ZRB_BOOT_IOVA 0x61000000ull
#define ZRB_MAX_BOOT_DATA 7u
/* All addresses describe already-owned, immutable physical mappings. The
 * board keeps its GMU, SQE, PAS metadata, framebuffer and Wi-Fi owners alive.
 * This view does not itself establish ownership. qualified() must bind the
 * actual g24/g34 owner, full CPU->PA/cache facts, current boot tables, root
 * extension and register/route state. It accepts the one runtime L1[0] only
 * when its value equals the privately reserved pool descriptor for this epoch.
 * No callback may infer HOP_RECLAIM after GMU startup. */
struct zrb_boot_view {
 void *cookie;
 int (*qualified)(void *,uint64_t epoch,uint64_t runtime_l1_entry);
 int (*read32)(void *,uint64_t physical,uint32_t *);
 int (*write32)(void *,uint64_t physical,uint32_t);
 int (*barrier)(void *);
 int (*delay_us)(void *,unsigned);
 uint64_t (*now_us)(void *);
 uint64_t epoch,root_pa,hfi_pa,pas_metadata_pa;
 volatile uint64_t *boot_tables; /* three live GPU4K tables, followed by a guard quarter */
 uint64_t *boot_mirror;          /* original owner's separate expected 1536 words */
 uint64_t boot_data_pa[ZRB_MAX_BOOT_DATA]; /* ring,color,fence,SQE x3[,depth] */
 uint32_t boot_data_count,chip_id,completed_wptr,reserved;
 void *ring,*fence;
 uint32_t ring_bytes,fence_bytes,rptr_shadow_offset,timestamp_offset;
};
/* Preparation hook: allocate a fresh private CPU16K backing via the controlled
 * NativeAdrenoMemory path; no HOP/reset claim, MMIO or page publication. Prefer
 * the pre-GMU window to reduce physical-contiguity allocation failures. */
int ziyi_gpu_runtime_reserve(uint64_t epoch);
/* Only after G34 DONE, original observer stopped, and actual GPU quiescence.
 * Adopts ring, appends one invalid L1[0] entry and synchronizes ASID0; no
 * TTBR/SCTLR/SMR/S2CR, power, firmware, PAS or reset writes. Refusal retains
 * all resources. Success is a runtime-driver gate, not a Metal/UI assertion. */
int ziyi_gpu_runtime_handoff(const struct zrb_boot_view *);
/* Register the source-defined IOAccelerator/IOAcceleratorES ancestry and the
 * scoped real NativeAdreno ABI service only after handoff and board facts. */
int ziyi_gpu_runtime_publish(void);
int ziyi_gpu_runtime_publish_with_bundle(const char *versioned_basename);
uint64_t ziyi_gpu_runtime_l1_entry(void);
int ziyi_gpu_runtime_ready(void);
/* Exact NativeAdrenoABI external method payloads; initially one admitted
 * client and one hardware queue. Unknown/cached-import methods fail closed.
 * IOService/UserClient wrapper serializes calls and controls actual CPU views. */
int ziyi_gpu_runtime_method(uint32_t selector,const void *input,size_t input_bytes,
 void *output,size_t *output_bytes);
int ziyi_gpu_runtime_method_for_client(unsigned client,uint32_t selector,const void *input,size_t input_bytes,
 void *output,size_t *output_bytes);
/* Returns a RETAINED IOBufferMemoryDescriptor for clientMemoryForType. */
void *ziyi_gpu_runtime_memory_for_type(uint32_t token,size_t *backing_bytes);
void *ziyi_gpu_runtime_memory_for_type_for_client(unsigned client,uint32_t token,size_t *backing_bytes);
/* Exact owned-service/client hooks for the target IOUserClient.cpp's three
 * admission gates. They never grant another service, type or process. */
int ziyi_gpu_runtime_allow_service_open(void *service,uint32_t connect_type);
int ziyi_gpu_runtime_allow_client_open(void *client,uint32_t connect_type);
/* Validated boot/runtime snapshot for machine-readable diagnostics. */
struct zrb_diagnostic {
 uint64_t epoch,pool_pa,runtime_l1_entry,owned_backing_bytes;
 uint32_t stage,error,failed_stage,poisoned,root_writes,tlb_writes,tlb_polls;
 uint32_t objects,mapped,submitted_fence,completed_fence,live_cpu_views;
 uint64_t last_mmio_address;
 uint32_t last_mmio_value,last_mmio_expected,last_mmio_mask,last_mmio_valid;
};
int ziyi_gpu_runtime_diagnostic(struct zrb_diagnostic *);
#ifdef __cplusplus
}
#endif
