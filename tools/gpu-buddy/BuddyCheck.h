/* SPDX-License-Identifier: MIT */
#pragma once
#include <stddef.h>
#include <stdint.h>
struct gpb_receipt {
 uint32_t passed,triangle_pixels,background_pixels,first_bad_byte,observed,expected,pixel_crc32;
};
/* 256-byte guards surround exactly 64x64 RGBA8 pixels copied by Metal. */
int gpb_check(const uint8_t*,size_t,struct gpb_receipt*);
