/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#pragma once
#include <stddef.h>
#include <stdint.h>
struct g36_sha {uint32_t h[8];uint64_t bytes;uint8_t tail[64];unsigned used;};
void g36_sha_init(struct g36_sha*);
void g36_sha_update(struct g36_sha*,const void*,size_t);
void g36_sha_final(struct g36_sha*,uint8_t[32]);
void g36_sha256(const void*,size_t,uint8_t[32]);
