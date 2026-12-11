# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A colour map as a DDS file in BC1 (DXT1: 4 bits a texel) with all its mipmap levels, as the crew's models carry
their maps (the port reads them as stored: crew_load.c image_make).

Each 4 x 4 block is encoded on its colours' main axis: its two ends (the extreme projections of its texels on the
axis through their mean along the largest eigenvector of their covariance) in RGB 5:6:5, the four colours between them,
each texel the nearest. Vectorised over the blocks with numpy; the levels are halved by averaging 2 x 2 texels.
"""
import struct

import numpy as np


def _to565(c):
    c = np.clip(np.rint(c), 0, 255).astype(np.int32)
    return ((c[..., 0] >> 3) << 11) | ((c[..., 1] >> 2) << 5) | (c[..., 2] >> 3)


def _from565(v):
    r = ((v >> 11) & 31) * 255.0 / 31.0
    g = ((v >> 5) & 63) * 255.0 / 63.0
    b = (v & 31) * 255.0 / 31.0
    return np.stack([r, g, b], axis=-1)


def _blocks(img):
    """The image (h, w, 3), padded to a multiple of 4, as (blocks, 16, 3) in rows of blocks."""
    h, w = img.shape[:2]
    H, W = (h + 3) // 4 * 4, (w + 3) // 4 * 4
    if (H, W) != (h, w):
        img = np.pad(img, ((0, H - h), (0, W - w), (0, 0)), mode='edge')
    b = img.reshape(H // 4, 4, W // 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3)
    return b.astype(np.float64)


def bc1_level(img):
    """One level (h, w, 3 uint8) encoded in BC1: its bytes."""
    px = _blocks(img)
    mean = px.mean(axis=1, keepdims=True)
    d = px - mean
    cov = np.einsum('bki,bkj->bij', d, d)
    v = np.ones((px.shape[0], 3)) / np.sqrt(3.0)
    for _ in range(8):
        v = np.einsum('bij,bj->bi', cov, v)
        n = np.linalg.norm(v, axis=1, keepdims=True)
        v = np.where(n > 1e-9, v / np.maximum(n, 1e-12), np.array([0.577, 0.577, 0.577]))
    proj = np.einsum('bki,bi->bk', d, v)
    lo = mean[:, 0] + v * proj.min(axis=1, keepdims=True)
    hi = mean[:, 0] + v * proj.max(axis=1, keepdims=True)
    c0, c1 = _to565(hi), _to565(lo)
    swap = c0 < c1
    c0, c1 = np.where(swap, c1, c0), np.where(swap, c0, c1)
    e0, e1 = _from565(c0), _from565(c1)
    pal = np.stack([e0, e1, (2 * e0 + e1) / 3.0, (e0 + 2 * e1) / 3.0], axis=1)
    dist = ((px[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(axis=3)
    idx = dist.argmin(axis=2)
    idx = np.where((c0 == c1)[:, None], 0, idx)
    bits = np.zeros(px.shape[0], dtype=np.uint64)
    for k in range(16):
        bits |= idx[:, k].astype(np.uint64) << np.uint64(2 * k)
    out = np.zeros((px.shape[0], 2), dtype=np.uint32)
    out[:, 0] = c0.astype(np.uint32) | (c1.astype(np.uint32) << 16)
    out[:, 1] = bits.astype(np.uint32)
    return out.astype('<u4').tobytes()


def _half(img):
    h, w = img.shape[:2]
    if h == 1 and w == 1:
        return img
    h2, w2 = max(1, h // 2), max(1, w // 2)
    f = img.astype(np.float64)
    if h > 1:
        f = (f[0:2 * h2:2] + f[1:2 * h2:2]) * 0.5
    if w > 1:
        f = (f[:, 0:2 * w2:2] + f[:, 1:2 * w2:2]) * 0.5
    return np.clip(np.rint(f), 0, 255).astype(np.uint8)


def dds_bc1(rgb):
    """The bytes of a DDS file: the picture (h, w, 3 uint8, sides powers of two) in BC1 with its mipmaps."""
    h, w = rgb.shape[:2]
    levels, data, img = 0, bytearray(), rgb
    while True:
        data += bc1_level(img)
        levels += 1
        if img.shape[0] == 1 and img.shape[1] == 1:
            break
        img = _half(img)
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000  # caps height width pixelformat mipmapcount linearsize
    header = struct.pack('<4sIIIIIII44x', b'DDS ', 124, flags, h, w, max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * 8,
                         0, levels)
    pixel = struct.pack('<II4sIIIII', 32, 0x4, b'DXT1', 0, 0, 0, 0, 0)
    caps = struct.pack('<IIIII', 0x1000 | 0x8 | 0x400000, 0, 0, 0, 0)
    return header + pixel + caps + bytes(data)
