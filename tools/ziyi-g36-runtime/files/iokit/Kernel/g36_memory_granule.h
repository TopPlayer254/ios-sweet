/* SPDX-License-Identifier: MIT */
/* CPU storage ownership is 16KiB; GPU BO boundaries stay at 4KiB. */
#pragma once
#include <stddef.h>
#include <stdint.h>
enum : size_t {G36CpuPageBytes=16384,G36CpuPageMask=16383};
static inline bool g36OwnedBackingBytes(size_t requested,size_t *backing)
{
    if(!backing || !requested || (requested&4095) || requested>SIZE_MAX-G36CpuPageMask)return false;
    *backing=(requested+G36CpuPageMask)&~G36CpuPageMask;
    return true;
}
/* The 4KiB subpages of one CPU page must share a physical CPU frame. */
static inline bool g36PhysicalSubpage(size_t offset,uint64_t physical,uint64_t *cpu_page)
{
    if(!cpu_page || !physical || ((offset|physical)&4095))return false;
    const size_t sub=offset&G36CpuPageMask;
    if(!sub) {
        if(physical&G36CpuPageMask)return false;
        *cpu_page=physical;
    }
    return *cpu_page && *cpu_page<=UINT64_MAX-sub && physical==*cpu_page+sub;
}
#if defined(G36_MEMORY_HOST_TEST)
extern "C" void g36MemoryTestBarrier(unsigned);
static inline void g36MemoryDsbSy() {g36MemoryTestBarrier(0);}
static inline void g36MemoryDsbSt() {g36MemoryTestBarrier(1);}
#elif defined(__aarch64__)
static inline void g36MemoryDsbSy() {__asm__ volatile("dsb sy":::"memory");}
static inline void g36MemoryDsbSt() {__asm__ volatile("dsb st":::"memory");}
#else
#error "ZiYi memory candidate requires ARM64 or the explicit host test double"
#endif
