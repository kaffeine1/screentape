# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the icon of the app: mkicon.py FOLDER.iconset (then iconutil makes an .icns of it)"""
import os
import struct
import sys
import zlib

import numpy as np


def rounded(x, y, half, radius):
    """Distance from the edge of a square with round corners, negative inside."""
    dx, dy = np.abs(x) - half + radius, np.abs(y) - half + radius
    return np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0) - radius


def picture(size):
    y, x = (np.mgrid[:size, :size] + 0.5) / size - 0.5
    out = np.zeros((size, size, 4))

    def paint(distance, colour):
        a = np.clip(0.5 - distance * size, 0, 1)[..., None]
        out[..., :3] = out[..., :3] * (1 - a) + np.array(colour) * a
        out[..., 3:] = np.maximum(out[..., 3:], a)

    r = np.hypot(x, y)
    shade = 1 - (y[..., None] + 0.4) * 0.35
    paint(rounded(x, y, 0.40, 0.09), np.array([62, 84, 122]) * shade)
    paint(np.abs(r - 0.235) - 0.030, [245, 245, 245])       # the dot that means recording
    paint(r - 0.145, [226, 62, 48])
    return np.uint8(np.clip(out * [1, 1, 1, 255], 0, 255).round())


def png(p):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    rows = b''.join(b'\0' + row.tobytes() for row in p)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', len(p), len(p), 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    os.makedirs(sys.argv[1], exist_ok=True)
    for size in 16, 32, 128, 256, 512:
        for scale, mark in (1, ''), (2, '@2x'):
            with open(os.path.join(sys.argv[1], f'icon_{size}x{size}{mark}.png'), 'wb') as f:
                f.write(png(picture(size * scale)))
