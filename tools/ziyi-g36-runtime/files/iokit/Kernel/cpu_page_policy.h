/* ZiYi runtime boundary: 16KiB CPU objects, 4KiB GPU translations. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct g36_cpu_profile {uint64_t compile_page,run_page,map_page,tcr,sctlr,ttbr1;};
struct g36_bo_plan {uint64_t requested,backing,zero_bytes,cpu_pages,gpu_pages;};
int g36_cpu_profile_valid(const struct g36_cpu_profile*);
int g36_bo_plan(const struct g36_cpu_profile*,uint64_t requested,uint64_t budget,
                uint64_t import_address,int imported,struct g36_bo_plan*);
int g36_physical_cpu_frame(uint64_t physical,uint32_t*ppnum,unsigned*gpu_subpage);
#ifdef __cplusplus
}
#endif
