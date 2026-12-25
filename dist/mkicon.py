# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Scrive le icone del pacchetto: mkicon.py drawer|guide|tool FILE.info"""
import struct
import sys

import numpy as np

W, H = 48, 32
GREY, BLACK, WHITE, BLUE = range(4)     # i primi quattro colori di Workbench


def picture(selected):
    p = np.zeros((H, W), np.uint8)
    p[2:30, 3:45] = BLACK               # una finestra...
    p[3:29, 4:44] = WHITE if selected else GREY
    p[3:8, 4:44] = BLUE
    p[8, 4:44] = BLACK
    y, x = np.mgrid[:H, :W]
    r = np.hypot(x - 23.5, y - 18.5)    # ...con il punto di chi registra
    p[r < 8] = BLACK
    p[r < 7] = BLUE if selected else WHITE
    p[r < 4] = BLACK
    return p


def image(p):
    planes = b''.join(np.packbits((p >> n) & 1, axis=1).tobytes() for n in range(2))
    return struct.pack('>5hIBBI', 0, 0, W, H, 2, 1, 3, 0, 0) + planes


def icon(kind):
    drawer = kind == 'drawer'
    tool = b'SYS:Utilities/MultiView\0' if kind == 'guide' else b''
    number = {'drawer': 2, 'tool': 3, 'guide': 4}[kind]
    stack = {'drawer': 0, 'tool': 32768, 'guide': 8192}[kind]
    out = struct.pack('>HH', 0xE310, 1)
    out += struct.pack('>I4h3H3IIIHI', 0, 0, 0, W, H, 6, 3, 1, 1, 1, 0, 0, 0, 0, 1)
    out += struct.pack('>BBIIIIIII', number, 0, bool(tool), 0,
                       0x80000000, 0x80000000, drawer, 0, stack)
    if drawer:
        out += struct.pack('>4hBBII5I4HH', 80, 60, 400, 150, 255, 255, 0, 0x0200127F,
                           0, 0, 0, 0, 0, 90, 40, 65535, 65535, 1)
        out += struct.pack('>ii', 0, 0)
    out += image(picture(False)) + image(picture(True))
    if tool:
        out += struct.pack('>I', len(tool)) + tool
    if drawer:
        out += struct.pack('>IH', 0, 0)
    return out


if __name__ == '__main__':
    open(sys.argv[2], 'wb').write(icon(sys.argv[1]))
