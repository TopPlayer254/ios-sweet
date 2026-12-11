/* SPDX-License-Identifier: MIT
 * CPU-owned diagnostics only. No MMIO reads, GPU waits or Metal capability claims.
 */
#ifndef ZIYI_GPU_DIAGNOSTIC_STATUS_H
#define ZIYI_GPU_DIAGNOSTIC_STATUS_H
#include <stdint.h>
#include <stddef.h>
#define GPD_MAGIC 0x31445047u
#define GPD_VERSION 1u
#define GPD_STATUS_PROPERTY "ZiyiGPUDiagnostics"
#define GPD_APP_PATH_PROPERTY "ZiyiGPUBuddyPath"
#define GPD_APP_BINARY_HASH_PROPERTY "ZiyiGPUBuddyBinarySHA256"
#define GPD_APP_INFO_HASH_PROPERTY "ZiyiGPUBuddyInfoSHA256"
#define GPD_REGISTRAR_PATH "/usr/libexec/ziyi-gpu-buddy-register-20261211"
#define GPD_REGISTRATION_PLIST "/System/Library/LaunchDaemons/org.ziyi.gpu-buddy-register-20261211.plist"
enum {GPD_PREPARED=1u,GPD_FACTS=2u,GPD_READY=4u,GPD_BOOT_DRAW=8u,
 GPD_PUBLISHED=16u,GPD_ASSETS_VERIFIED=32u};
struct gpd_status {
 uint32_t magic;uint16_t version,bytes;uint32_t flags,reserved;
 uint64_t snapshot_ns,epoch,boot_failure,publication_failure;
 uint64_t ui_submits,ui_completions,ui_last_completion_ns;
 uint64_t buddy_submits,buddy_completions,buddy_last_completion_ns;
 uint32_t fps_milli,copy_us_avg,copy_us_max,queue_us_max;
 uint32_t facts_mask,facts_error,reserved_tail[2];
};
static inline int gpd_status_valid(const struct gpd_status*s){
 return s&&s->magic==GPD_MAGIC&&s->version==GPD_VERSION&&s->bytes==128&&
  !s->reserved&&!s->reserved_tail[0]&&!s->reserved_tail[1]&&!(s->flags&~63u)&&
  (!(s->flags&GPD_READY)||((s->flags&(GPD_PREPARED|GPD_FACTS))==(GPD_PREPARED|GPD_FACTS)))&&
  (!(s->flags&GPD_PUBLISHED)||(s->flags&GPD_READY));
}
/* Active means recent, fence-confirmed compositor work. It is not a proof
 * that every UI effect/frame or any other application is GPU rendered. */
static inline int gpd_ui_gpu_active(const struct gpd_status*s,uint64_t now_ns){
 return gpd_status_valid(s)&&(s->flags&(GPD_READY|GPD_PUBLISHED))==(GPD_READY|GPD_PUBLISHED)&&
  !s->boot_failure&&!s->publication_failure&&!s->facts_error&&s->ui_completions&&s->ui_last_completion_ns&&
  now_ns>=s->ui_last_completion_ns&&now_ns-s->ui_last_completion_ns<=2000000000ull;
}
#if defined(__cplusplus)
static_assert(sizeof(gpd_status)==128,"GPU diagnostic record ABI");
extern "C" {
#else
_Static_assert(sizeof(struct gpd_status)==128,"GPU diagnostic record ABI");
#endif
/* Implementations read atomics only and never acquire the GPU runtime lock. */
struct gpd_facts {uint32_t version,bytes,read_mask,match_mask,actual[5],expected[5],error,reserved;};
void ziyi_gpu_diag_snapshot(struct gpd_status*);
void ziyi_gpu_diag_facts(struct gpd_facts*);
void ziyi_gpu_diag_publication(uint32_t stage,uint32_t error);
void ziyi_gpu_diag_published(void);
int ziyi_gpu_diag_app(const char*,const uint8_t[32],const uint8_t[32]);
void ziyi_gpu_diag_boot(uint64_t epoch,uint32_t stage,uint32_t error);
void ziyi_gpu_diag_frame(uint32_t fps_milli,uint32_t copy_us_avg,uint32_t copy_us_max,uint32_t queue_us_max);
void ziyi_gpu_diag_publish_snapshot(void);
#if defined(__cplusplus)
}
#endif
#endif
