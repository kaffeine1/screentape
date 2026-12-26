# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws the icons of the package: mkicon.py drawer|guide|tool|tool-os4 FILE.info

Flat and small, with few colours: the corners of a selection and the red dot of recording.
In every file there are three versions of the same drawing: in four colours for Workbench up to
3.1, in 256 colours for those from 3.5 on (FORM ICON), and with smooth transparency for the
icon.library versions that know it (ARGB). Each one has the second image, for the selected icon.

On AmigaOS 4 the icons are 64x64 with the drawing in the middle; AmiDock shows a smaller one as it
is, resting at the bottom: tool-os4 is the program's icon in that size."""
import struct
import sys
import zlib

import numpy as np

FINE = 16                               # points per side in every pixel: only curves come out smooth
EMPTY, EDGE, BODY, PALE, RED, DEEP = range(6)
COLOURS = {False: ('#000000', '#8DB4D6', '#234E7A', '#DBE6EF', '#D2574F', '#17375A'),
           True: ('#000000', '#DBE6EF', '#3F7DB8', '#FFFFFF', '#E0574E', '#17375A')}     # selected
# the pens of the Workbench: 0 grey, 1 black, 2 white, 3 blue
PENS = {False: (0, 1, 3, 2, 2, 1), True: (0, 2, 1, 2, 3, 3)}
GREY = 170


# ---- the drawings ----

class Drawing:
    """Sizes in pixels of the icon; every shape covers those before it."""
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.y, self.x = (np.mgrid[:h * FINE, :w * FINE] + 0.5) / FINE
        self.ink = np.zeros(self.x.shape, int)

    def rect(self, x, y, w, h, ink, r=0, low=None):
        """r: radius of the corners; low: of the ones at the bottom, if it is different."""
        dx, dy = np.abs(self.x - x - w / 2) - w / 2, np.abs(self.y - y - h / 2) - h / 2
        r = np.where(self.y < y + h / 2, r, r if low is None else low)
        corner = (dx > -r) & (dy > -r) & (np.hypot(dx + r, dy + r) > r)
        self.ink[(dx < 0) & (dy < 0) & ~corner] = ink

    def circle(self, x, y, r, ink):
        self.ink[np.hypot(self.x - x, self.y - y) < r] = ink

    def slope(self, y, h, top, bottom, ink):
        """Trapezium: top and bottom are the ends (left, right) of the two horizontal sides."""
        t = (self.y - y) / h
        left, right = (a + (b - a) * t for a, b in zip(top, bottom))
        self.ink[(t > 0) & (t < 1) & (self.x > left) & (self.x < right)] = ink

    def corners(self, x, y, w, h, arm, thick=2):
        """The corners of a selection."""
        for a in x, x + w - arm:
            for b in y, y + h - thick:
                self.rect(a, b, arm, thick, PALE)
        for a in x, x + w - thick:
            for b in y, y + h - arm:
                self.rect(a, b, thick, arm, PALE)

    def panel(self, x, y, w, h, r):
        self.rect(x, y, w, h, EDGE, r)
        self.rect(x + 1, y + 1, w - 2, h - 2, BODY, r - 1)

    def share(self):
        """How much of every pixel goes to each ink."""
        cells = self.ink.reshape(self.h, FINE, self.w, FINE)
        return np.stack([(cells == n).mean((1, 3)) for n in range(len(PENS[False]))], 2)


def draw(kind, chosen):
    if kind == 'tool':
        d = Drawing(36, 36)
        d.panel(0, 0, 36, 36, 5)
        d.corners(7, 7, 22, 22, 7)
        d.circle(18, 18, 5, RED)
    elif kind == 'tool-os4':
        d = Drawing(64, 64)
        d.panel(5, 5, 54, 54, 8)
        d.corners(15, 15, 34, 34, 11, 3)
        d.circle(32, 32, 8, RED)
    elif kind == 'drawer':
        d = Drawing(48, 28)
        if chosen:                      # it opens
            d.slope(0, 10, (6, 42), (1, 47), EDGE)
            d.slope(1, 9, (7, 41), (2.5, 45.5), DEEP)
        d.panel(0, 8, 48, 20, 3)
        d.rect(7, 16, 16, 4, PALE, 1)
        d.corners(30, 13, 11, 10, 4)
    else:
        d = Drawing(38, 28)
        d.panel(0, 0, 38, 28, 3)
        for x in 3, 20:
            d.rect(x, 2, 15, 21, PALE, 2, 0)
        for x, y, w in (6, 7, 9), (6, 11, 9), (6, 15, 9), (23, 7, 9), (23, 11, 9), (23, 15, 5):
            d.rect(x, y, w, 2, BODY)
        d.slope(0, 3, (17, 21), (19, 19), EMPTY)
        d.slope(25, 3, (19, 19), (16, 22), EMPTY)
    return d.share()


def colour(share, chosen):
    """RGBA from 0 to 255."""
    inks = np.array([list(bytes.fromhex(c[1:])) for c in COLOURS[chosen]])
    seen = 1 - share[..., :1]
    rgb = share[..., 1:] @ inks[1:] / np.maximum(seen, 1e-6)
    return np.round(np.concatenate([rgb, seen * 255], 2)).astype(int)


# ---- four colours ----

def four(share, chosen):
    return np.array(PENS[chosen])[share.argmax(2)]


def image(pens):
    h, w = pens.shape
    pens = np.pad(pens, ((0, 0), (0, -w % 16)))         # rows of whole words
    planes = b''.join(np.packbits((pens >> n) & 1, axis=1).tobytes() for n in range(2))
    return struct.pack('>5hIBBI', 0, 0, w, h, 2, 1, 3, 0, 0) + planes


# ---- 256 colours ----

def bits(values, depth):
    """RLE of IMAG: c < 128: c + 1 values; otherwise one repeated 257 - c times."""
    out, i, n = [], 0, len(values)

    def put(v, size):
        out.extend((v >> k) & 1 for k in range(size - 1, -1, -1))

    def run(at):
        k = at
        while k < n and k - at < 128 and values[k] == values[at]:
            k += 1
        return k - at
    while i < n:
        same = run(i)
        if same > 1:
            put(257 - same, 8)
            put(values[i], depth)
            i += same
            continue
        j = i + 1
        while j < n and j - i < 128 and run(j) < 3:
            j += 1
        put(j - i - 1, 8)
        for v in values[i:j]:
            put(v, depth)
        i = j
    return np.packbits(out).tobytes()


def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + bytes(len(data) & 1)


def imag(p):
    seen = p[..., 3] >= 128             # here a pixel is there or not: the edges stay sharp
    colours, which = np.unique(p[seen][:, :3], axis=0, return_inverse=True)
    pixels = np.zeros(seen.shape, int)                  # 0: transparent
    pixels[seen] = which.ravel() + 1
    pixels = pixels.ravel().tolist()
    colours = [GREY] * 3 + colours.ravel().tolist()
    depth = max(1, (len(colours) // 3 - 1).bit_length())
    a, b = bits(pixels, depth), bits(colours, 8)
    return struct.pack('>6BHH', 0, len(colours) // 3 - 1, 3, 1, 1, depth, len(a) - 1, len(b) - 1) + a + b, len(colours)


def argb(p):
    z = zlib.compress(p[..., [3, 0, 1, 2]].astype(np.uint8).tobytes(), 9)
    return struct.pack('>IIH', 1, len(z) - 1, 0) + z


def form(pictures):
    parts = [imag(p) for p in pictures]
    h, w = pictures[0].shape[:2]
    face = struct.pack('>4BH', w - 1, h - 1, 0, 0x11, max(n for _, n in parts) - 1)
    return chunk(b'FORM', b'ICON' + chunk(b'FACE', face) + b''.join(chunk(b'IMAG', d) for d, _ in parts)
                 + b''.join(chunk(b'ARGB', argb(p)) for p in pictures))


# ---- the file ----

def icon(kind):
    shares = [draw(kind, chosen) for chosen in (False, True)]
    h, w = shares[0].shape[:2]
    drawer = kind == 'drawer'
    tool = b'SYS:Utilities/MultiView\0' if kind == 'guide' else b''
    number = {'drawer': 2, 'tool': 3, 'tool-os4': 3, 'guide': 4}[kind]
    stack = {'drawer': 0, 'tool': 32768, 'tool-os4': 32768, 'guide': 8192}[kind]
    out = struct.pack('>HH', 0xE310, 1)
    out += struct.pack('>I4h3H3IIIHI', 0, 0, 0, w, h, 6, 3, 1, 1, 1, 0, 0, 0, 0, 1)
    out += struct.pack('>BBIIIIIII', number, 0, bool(tool), 0,
                       0x80000000, 0x80000000, drawer, 0, stack)
    if drawer:
        out += struct.pack('>4hBBII5I4HH', 80, 60, 400, 150, 255, 255, 0, 0x0200127F,
                           0, 0, 0, 0, 0, 90, 40, 65535, 65535, 1)
        out += struct.pack('>ii', 0, 0)
    for chosen in False, True:
        out += image(four(shares[chosen], chosen))
    if tool:
        out += struct.pack('>I', len(tool)) + tool
    if drawer:
        out += struct.pack('>IH', 0, 0)
    return out + form([colour(shares[chosen], chosen) for chosen in (False, True)])


if __name__ == '__main__':
    data = icon(sys.argv[1])
    with open(sys.argv[2], 'wb') as f:
        f.write(data)
