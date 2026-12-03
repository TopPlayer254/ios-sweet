/* SPDX-License-Identifier: MIT */
#include "ZiyiMetalPolicy.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    assert(ziyi_metal_process_allowed("backboardd"));
#if ZIYI_GPU_BUDDY_TEST
    assert(ziyi_metal_process_allowed("GPUBuddy"));
#else
    assert(!ziyi_metal_process_allowed("GPUBuddy"));
#endif
    assert(!ziyi_metal_process_allowed("GPUBuddy2"));
    assert(!ziyi_metal_process_allowed("GPU Buddy"));
    const char *denied[] = {NULL,"","Backboardd","backboardd2","SpringBoard",
        "PosterBoard","iconservicesagent","*","backboardd,SpringBoard"};
    for (unsigned i=0;i<sizeof denied/sizeof denied[0];++i)
        assert(!ziyi_metal_process_allowed(denied[i]));
    assert(ziyi_metal_import_range_valid(0x40000,0x4000));
    assert(ziyi_metal_import_range_valid(0x40000,0x8000));
    assert(!ziyi_metal_import_range_valid(0,0x4000));
    assert(!ziyi_metal_import_range_valid(0x40000,0));
    assert(!ziyi_metal_import_range_valid(0x41000,0x4000));
    assert(!ziyi_metal_import_range_valid(0x40000,0x1000));
    assert(!ziyi_metal_import_range_valid(0xffffffffffffc000ULL,0x4000));
    assert(ziyi_metal_cpu_map_valid(0x1000,0x40000,0x4000,0));
    assert(ziyi_metal_cpu_map_valid(0x4000,0x40000,0x4000,0x40000));
    assert(ziyi_metal_cpu_map_valid(0x5000,0x40000,0x8000,0));
    assert(!ziyi_metal_cpu_map_valid(0,0x40000,0x4000,0));
    assert(!ziyi_metal_cpu_map_valid(1,0x40000,0x4000,0));
    assert(!ziyi_metal_cpu_map_valid(0x1000,0x41000,0x4000,0));
    assert(!ziyi_metal_cpu_map_valid(0x1000,0x40000,0x1000,0));
    assert(!ziyi_metal_cpu_map_valid(0x1000,0x40000,0x8000,0));
    assert(!ziyi_metal_cpu_map_valid(0x1000,0x40000,0x4000,0x50000));
    assert(!ziyi_metal_cpu_map_valid(0xfffffffffffff000ULL,0x40000,0x4000,0));
    assert(!ziyi_metal_cpu_map_valid(0x4000,0xffffffffffffc000ULL,0x4000,0));
    puts("G36_METAL_PUBLICATION_AND_CPU16_CONTRACT_PASS");
    return 0;
}
