/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A JPEG as opaque RGBA, the kinds the game's D3DX reads (sequential or progressive DCT, Huffman, 8-bit; one or three
   components); 0 for the others (lossless, hierarchical, arithmetic coding), as D3DX refuses them. */
#pragma once

#include "image.h"

int jpeg_decode(const uint8_t *data, size_t size, Image *out);
