/* SPDX-License-Identifier: MIT
 * Ziyi owns 16-KiB CPU pages while the Adreno SMMU maps 4-KiB GPU pages.
 * These predicates validate owned ranges; they never enlarge an import.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define ZIYI_METAL_CPU_PAGE 16384u
#define ZIYI_METAL_GPU_PAGE 4096u


static inline int ziyi_metal_import_range_valid(uint64_t address, uint64_t bytes) {
    return address && bytes && !((address | bytes) & (ZIYI_METAL_CPU_PAGE - 1u)) &&
        address <= UINT64_MAX - bytes;
}

/* A 4-KiB logical BO can own a 16-KiB CPU backing. Only its logical bytes are
 * mapped into the GPU. The returned CPU map must cover exactly that backing,
 * at a whole CPU page, without silently changing a placed-map request.
 */
static inline int ziyi_metal_cpu_map_valid(uint64_t logical_bytes,
    uint64_t address, uint64_t returned_bytes, uint64_t placed_address) {
    if (!logical_bytes || (logical_bytes & (ZIYI_METAL_GPU_PAGE - 1u)) ||
        logical_bytes > UINT64_MAX - (ZIYI_METAL_CPU_PAGE - 1u)) return 0;
    const uint64_t backing = (logical_bytes + ZIYI_METAL_CPU_PAGE - 1u) &
        ~(uint64_t)(ZIYI_METAL_CPU_PAGE - 1u);
    return address && !(address & (ZIYI_METAL_CPU_PAGE - 1u)) &&
        returned_bytes == backing && address <= UINT64_MAX - backing &&
        (!placed_address || address == placed_address);
}

/* Copying a known retained IOSurface reads exactly its logical allocation.
 * This is not a pin/import: no page rounding or adjacent bytes are allowed.
 */
static inline int ziyi_metal_copy_range_valid(uint64_t address,uint64_t bytes) {
    return address && bytes && address<=UINT64_MAX-bytes;
}
