#ifndef RFX_ETC2_DECODE_H
#define RFX_ETC2_DECODE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
/* Decodes width*height RGBA8_ETC2_EAC texture blocks (16 bytes per 4x4 block) to tightly packed RGBA8. */
bool rfx_decode_etc2_rgba8_eac(const uint8_t *src, size_t src_bytes, unsigned width, unsigned height, uint8_t *dst_rgba);
#endif
