/* SPDX-License-Identifier: MIT */
#include "ZiyiMetalPolicy.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    char marker[256];
    const char *legacy="/System/Library/Extensions/NativeAdrenoMetal.bundle/NativeAdrenoMetal";
    const char *versioned="/System/Library/Extensions/NativeAdrenoMetal-g36-0123abcd.bundle/NativeAdrenoMetal";
    assert(ziyi_metal_marker_path(legacy,marker,sizeof marker));
    assert(strcmp(marker,"/System/Library/Extensions/NativeAdrenoMetal.publish")==0);
    assert(ziyi_metal_marker_path(versioned,marker,sizeof marker));
    const char *expected="/System/Library/Extensions/NativeAdrenoMetal-g36-0123abcd.publish";
    assert(strcmp(marker,expected)==0);
    const size_t exact=strlen(expected)+1;
    assert(ziyi_metal_marker_path(versioned,marker,exact));
    assert(!ziyi_metal_marker_path(versioned,marker,exact-1) && marker[0]==0);
    const char *badImages[]={NULL,"", "NativeAdrenoMetal.bundle/NativeAdrenoMetal",
      "/System//NativeAdrenoMetal.bundle/NativeAdrenoMetal",
      "/System/../NativeAdrenoMetal.bundle/NativeAdrenoMetal",
      "/System/./NativeAdrenoMetal.bundle/NativeAdrenoMetal",
      "/System/NativeAdrenoMetal-g36-0123ABCD.bundle/NativeAdrenoMetal",
      "/System/NativeAdrenoMetal-g36-0123abcz.bundle/NativeAdrenoMetal",
      "/System/NativeAdrenoMetal-g36-0123abc.bundle/NativeAdrenoMetal",
      "/System/NativeAdrenoMetal-g36-0123abcde.bundle/NativeAdrenoMetal",
      "/System/Other.bundle/NativeAdrenoMetal",
      "/System/NativeAdrenoMetal.bundle/Other",
      "/System/NativeAdrenoMetal.bundle/NativeAdrenoMetal/extra",
      "/Sys\\tem/NativeAdrenoMetal.bundle/NativeAdrenoMetal",
      "/Sys\ntem/NativeAdrenoMetal.bundle/NativeAdrenoMetal"};
    for(unsigned i=0;i<sizeof badImages/sizeof badImages[0];++i)
      assert(!ziyi_metal_marker_path(badImages[i],marker,sizeof marker) && marker[0]==0);
    assert(!ziyi_metal_marker_path(legacy,NULL,256));
    assert(!ziyi_metal_marker_path(legacy,marker,0));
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
    assert(ziyi_metal_copy_range_valid(0x40000,8192));
    assert(ziyi_metal_copy_range_valid(0x40000,37));
    assert(!ziyi_metal_copy_range_valid(0,8192));
    assert(!ziyi_metal_copy_range_valid(0x40000,0));
    assert(!ziyi_metal_copy_range_valid(UINT64_MAX-36,37));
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
