// EASTER EGG: the hidden poster described in lib/tide_core/src/easter_egg.h (read that first).
// 800 x 480 RGB565, run-length encoded as (count, color) pairs; tide::decodeEggImage() unpacks it.
// Made by tools/egg/make_image.mjs from tools/egg/egg.svg.
#pragma once

#include <cstddef>
#include <cstdint>

extern const uint16_t EGG_IMAGE_RLE[];
extern const size_t EGG_IMAGE_RLE_LEN;
