/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "ZiyiRuntimeBoot.h"
#define ZRB_GPU_PAGE 4096u
#define ZRB_CPU_PAGE 16384u
#define ZRB_L3_COUNT 256u
#define ZRB_MAX_OBJECTS 4096u
#define ZRB_MAX_IBS 512u
#define ZRB_MAX_BO_BYTES 0x10000000ull
#define ZRB_BACKING_BUDGET 0x20000000ull
enum zrb_status {ZRB_OK,ZRB_ARGUMENT,ZRB_NOT_READY,ZRB_OWNER,ZRB_TABLE,
 ZRB_IO,ZRB_TIMEOUT,ZRB_BUSY,ZRB_STALE,ZRB_RANGE,ZRB_MEMORY,ZRB_POISONED,ZRB_UNSUPPORTED};
enum zrb_stage {ZRB_NEW,ZRB_PREPARED,ZRB_ROOT_LIVE,ZRB_ACTIVE,ZRB_REFUSED=15};
struct zrb_allocation {void *owner,*cpu;uint64_t logical_bytes,backing_bytes;};
struct zrb_ib {uint64_t iova,bytes;};
struct zrb_ops {
 void *cookie;
 /* New private allocations only. Never import, recolor or enlarge an existing
  * CPU/IOSurface mapping. Allocation zeroes the whole CPU16K backing. */
 int (*allocate_nc)(void *,uint64_t logical_bytes,uint64_t byte_budget,struct zrb_allocation *);
 int (*physical_page)(void *,const struct zrb_allocation *,uint64_t offset,uint64_t *pa);
 int (*verify_nc)(void *,const struct zrb_allocation *);
 int (*hold)(void *,const struct zrb_allocation *);
 int (*retire)(void *,const struct zrb_allocation *);
 int (*release)(void *,struct zrb_allocation *);
 int (*publish)(void *,const struct zrb_allocation *,uint64_t,uint64_t);
 int (*acquire)(void *,const struct zrb_allocation *,uint64_t,uint64_t);
 /* The real Ring adapter supplies a fresh serial only after its one WPTR
  * publication; an error can leave a borrower and poisons this runtime. */
 int (*submit)(void *,const struct zrb_ib *,size_t,uint32_t *serial);
 /* 1=actual CP fence observed, 0=bounded timeout, -1=fault/uncertain. */
 int (*wait)(void *,uint32_t serial,uint32_t timeout_us,uint32_t *observed);
};
struct zrb_object {
 struct zrb_allocation allocation;
 uint64_t handle,iova;
 uint32_t generation,used,mapped,permissions,last_fence,cpu_token,cpu_views,held,alignment,client;
 uint8_t metadata[64];uint32_t metadata_bytes;
};
/* All calls are serialized by the kernel resource/IOUserClient gate. The
 * object owns a boot-lifetime reference to the private NC table pool. */
struct zrb_vm {
 struct zrb_boot_view boot;
 struct zrb_ops ops;
 struct zrb_allocation pool;
 uint64_t pool_pa;
 struct zrb_diagnostic d;
 uint32_t initialized,root_published,ring_ready,current_client;
 uint64_t current_va_start,current_va_bytes;
 struct zrb_object objects[ZRB_MAX_OBJECTS];
};
#ifdef __cplusplus
extern "C" {
#endif
int zrb_prepare(struct zrb_vm *,const struct zrb_boot_view *,const struct zrb_ops *,
 const struct zrb_allocation *,uint64_t pool_pa);
int zrb_activate(struct zrb_vm *);
int zrb_set_ring_ready(struct zrb_vm *);
int zrb_guard(struct zrb_vm *,int require_idle);
int zrb_bo_alloc(struct zrb_vm *,uint64_t bytes,unsigned align_log2,uint64_t *handle);
int zrb_bo_map(struct zrb_vm *,uint64_t handle,uint64_t iova,unsigned permissions,
 unsigned writeback,unsigned shareability,uint64_t *actual_iova);
int zrb_bo_free(struct zrb_vm *,uint64_t handle);
int zrb_cpu_map(struct zrb_vm *,uint64_t handle,uint32_t *token,uint64_t *bytes);
int zrb_cpu_unmap(struct zrb_vm *,uint64_t handle,uint32_t token);
const struct zrb_allocation *zrb_memory_for_token(struct zrb_vm *,uint32_t token);
int zrb_submit(struct zrb_vm *,const uint64_t *handles,const struct zrb_ib *,size_t,
 uint32_t *fence);
int zrb_wait(struct zrb_vm *,uint32_t fence,uint32_t timeout_us);
struct zrb_object *zrb_find(struct zrb_vm *,uint64_t handle);
int zrb_vm_audit(struct zrb_vm *);
#ifdef __cplusplus
}
#endif
