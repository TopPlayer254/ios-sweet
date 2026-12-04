/* SPDX-License-Identifier: MIT */
#ifndef NATIVE_ADRENO_GENERATION_H
#define NATIVE_ADRENO_GENERATION_H
#include <stdint.h>

/* The generation selects CP packets, RBBM interrupt bits and register setup. */
enum NativeAdrenoGeneration : uint32_t {
    NativeAdrenoA740 = 0,
    NativeAdrenoA642L = 1,
    /* Explicit packet-family selection for the already-running ziyi A662.
     * This does not select the A642L platform power, clock or MMU code. */
    NativeAdrenoA662 = 2
};

#endif
