/* SPDX-License-Identifier: MIT */
#include "NativeAdrenoMemory.h"
#include "cpu_page_policy.h"
static_assert(PAGE_SHIFT==14,"ZiYi runtime requires the existing 16KiB XNU");
#include <kern/cpu_data.h>
#include <vm/vm_map.h>
#include <mach/vm_param.h>
#include <vm/memory_types.h>
#include <pexpert/pexpert.h>
extern "C" uint64_t gPhysBase,gPhysSize;
extern "C" unsigned int pmap_cache_attributes(ppnum_t pn);
/* The board diagnostic ABI retains these zero-valued counters. */
extern "C" {volatile uint64_t native_adreno_cache_stats[5];}
extern "C" {volatile uint64_t native_adreno_reassert_ticks;}

IOReturn NativeAdrenoQueryCpu4K(NativeAdrenoCpuState *out)
{
    if(!out)return kIOReturnBadArgument;
    *out={};
    disable_preemption();
    __asm__ volatile("mrs %0, tcr_el1" : "=r"(out->tcr));
    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(out->ttbr0));
    __asm__ volatile("mrs %0, ttbr1_el1" : "=r"(out->ttbr1));
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(out->sctlr));
    out->kernel_page_bytes=page_size;
    out->kernel_map_page_bytes=vm_map_page_size(kernel_map);
    enable_preemption();
    const g36_cpu_profile profile={PAGE_SIZE,out->kernel_page_bytes,out->kernel_map_page_bytes,out->tcr,out->sctlr,out->ttbr1};
    bool native=g36_cpu_profile_valid(&profile);
    return native?kIOReturnSuccess:kIOReturnUnsupported;
}
NativeAdrenoCpuCacheMode NativeAdrenoQueryPageCacheMode(uint64_t physical)
{
    if((physical&4095) || physical<gPhysBase || physical-gPhysBase>=gPhysSize ||
        gPhysSize-(physical-gPhysBase)<4096) {
        return NativeAdrenoCpuCacheMode::Unknown;
    }

    uint32_t frame=0;unsigned gpu_subpage=0;
    if(!g36_physical_cpu_frame(physical,&frame,&gpu_subpage))return NativeAdrenoCpuCacheMode::Unknown;
    const unsigned attribute=pmap_cache_attributes((ppnum_t)frame)&VM_WIMG_MASK;
    switch(attribute) {
        case VM_WIMG_COPYBACK:
        case VM_WIMG_INNERWBACK:
        case VM_WIMG_WTHRU:
            return NativeAdrenoCpuCacheMode::Cached;
        case VM_WIMG_WCOMB:
            return NativeAdrenoCpuCacheMode::NormalUncached;
        case VM_WIMG_RT: {
            int managed_rt_normal=0;
            PE_parse_boot_argn("ziyi-managed-rt-normal",&managed_rt_normal,sizeof(managed_rt_normal));
            if(managed_rt_normal==1) {
                return NativeAdrenoCpuCacheMode::NormalUncached;
            }
            return NativeAdrenoCpuCacheMode::Unknown;
        }
        default:
            return NativeAdrenoCpuCacheMode::Unknown;
    }
}
