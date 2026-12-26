# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Disegna le icone del pacchetto: mkicon.py drawer|guide|tool FILE.info

Piatte e piccole, con pochi colori: gli angoli di una selezione e il punto rosso della registrazione.
In ogni file ci sono tre versioni dello stesso disegno: a quattro colori per i Workbench fino al
3.1, a 256 colori per quelli dal 3.5 in poi (FORM ICON), e con la trasparenza sfumata per le
icon.library che la conoscono (ARGB). Ognuna ha la seconda immagine, per l'icona scelta."""
import struct
import sys
import zlib

import numpy as np

FINE = 16                               # punti per lato in ogni pixel: solo le curve ne escono sfumate
EMPTY, EDGE, BODY, PALE, RED, DEEP = range(6)
COLOURS = {False: ('#000000', '#8DB4D6', '#234E7A', '#DBE6EF', '#D2574F', '#17375A'),
           True: ('#000000', '#DBE6EF', '#3F7DB8', '#FFFFFF', '#E0574E', '#17375A')}     # quella scelta
# le penne del Workbench: 0 grigio, 1 nero, 2 bianco, 3 blu
PENS = {False: (0, 1, 3, 2, 2, 1), True: (0, 2, 1, 2, 3, 3)}
GREY = 170


# ---- i disegni ----

class Drawing:
    """Misure in pixel dell'icona; ogni forma copre quelle di prima."""
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.y, self.x = (np.mgrid[:h * FINE, :w * FINE] + 0.5) / FINE
        self.ink = np.zeros(self.x.shape, int)

    def rect(self, x, y, w, h, ink, r=0, low=None):
        """r: raggio degli angoli; low: di quelli in basso, se e' diverso."""
        dx, dy = np.abs(self.x - x - w / 2) - w / 2, np.abs(self.y - y - h / 2) - h / 2
        r = np.where(self.y < y + h / 2, r, r if low is None else low)
        corner = (dx > -r) & (dy > -r) & (np.hypot(dx + r, dy + r) > r)
        self.ink[(dx < 0) & (dy < 0) & ~corner] = ink

    def circle(self, x, y, r, ink):
        self.ink[np.hypot(self.x - x, self.y - y) < r] = ink

    def slope(self, y, h, top, bottom, ink):
        """Trapezio: top e bottom sono gli estremi (sinistra, destra) dei due lati orizzontali."""
        t = (self.y - y) / h
        left, right = (a + (b - a) * t for a, b in zip(top, bottom))
        self.ink[(t > 0) & (t < 1) & (self.x > left) & (self.x < right)] = ink

    def corners(self, x, y, w, h, arm):
        """Gli angoli di una selezione."""
        for a in x, x + w - arm:
            for b in y, y + h - 2:
                self.rect(a, b, arm, 2, PALE)
        for a in x, x + w - 2:
            for b in y, y + h - arm:
                self.rect(a, b, 2, arm, PALE)

    def panel(self, x, y, w, h, r):
        self.rect(x, y, w, h, EDGE, r)
        self.rect(x + 1, y + 1, w - 2, h - 2, BODY, r - 1)

    def share(self):
        """Quanta parte di ogni pixel tocca a ogni inchiostro."""
        cells = self.ink.reshape(self.h, FINE, self.w, FINE)
        return np.stack([(cells == n).mean((1, 3)) for n in range(len(PENS[False]))], 2)


def draw(kind, chosen):
    if kind == 'tool':
        d = Drawing(36, 36)
        d.panel(0, 0, 36, 36, 5)
        d.corners(7, 7, 22, 22, 7)
        d.circle(18, 18, 5, RED)
    elif kind == 'drawer':
        d = Drawing(48, 28)
        if chosen:                      # si apre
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
    """RGBA da 0 a 255."""
    inks = np.array([list(bytes.fromhex(c[1:])) for c in COLOURS[chosen]])
    seen = 1 - share[..., :1]
    rgb = share[..., 1:] @ inks[1:] / np.maximum(seen, 1e-6)
    return np.round(np.concatenate([rgb, seen * 255], 2)).astype(int)


# ---- quattro colori ----

def four(share, chosen):
    return np.array(PENS[chosen])[share.argmax(2)]


def image(pens):
    h, w = pens.shape
    pens = np.pad(pens, ((0, 0), (0, -w % 16)))         # righe di parole intere
    planes = b''.join(np.packbits((pens >> n) & 1, axis=1).tobytes() for n in range(2))
    return struct.pack('>5hIBBI', 0, 0, w, h, 2, 1, 3, 0, 0) + planes


# ---- 256 colori ----

def bits(values, depth):
    """RLE di IMAG: c < 128: c + 1 valori; altrimenti uno ripetuto 257 - c volte."""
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
    seen = p[..., 3] >= 128             # qui un pixel c'e' o non c'e': i bordi restano netti
    colours, which = np.unique(p[seen][:, :3], axis=0, return_inverse=True)
    pixels = np.zeros(seen.shape, int)                  # 0: trasparente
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


# ---- il file ----

def icon(kind):
    shares = [draw(kind, chosen) for chosen in (False, True)]
    h, w = shares[0].shape[:2]
    drawer = kind == 'drawer'
    tool = b'SYS:Utilities/MultiView\0' if kind == 'guide' else b''
    number = {'drawer': 2, 'tool': 3, 'guide': 4}[kind]
    stack = {'drawer': 0, 'tool': 32768, 'guide': 8192}[kind]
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
