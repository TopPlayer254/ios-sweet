/* SPDX-License-Identifier: MIT */
#pragma once
#include "ZiyiNativeMemoryContract.h"
#include <string.h>
#ifndef ZIYI_GPU_BUDDY_TEST
#define ZIYI_GPU_BUDDY_TEST 0
#endif
static inline int ziyi_metal_process_allowed(const char *name) {
    if(!name)return 0;
    if(strcmp(name,"backboardd")==0)return 1;
#if ZIYI_GPU_BUDDY_TEST
    return strcmp(name,"GPUBuddy")==0;
#else
    return 0;
#endif
}
