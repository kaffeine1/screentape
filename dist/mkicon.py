# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Fa le icone del pacchetto dai disegni in dist/icons: mkicon.py drawer|guide|tool FILE.info

In ogni file ci sono tre versioni dello stesso disegno: a quattro colori per i Workbench fino al
3.1, a 256 colori per quelli dal 3.5 in poi (FORM ICON), e con la trasparenza sfumata per le
icon.library che la conoscono (ARGB). Ognuna ha la seconda immagine, per l'icona scelta."""
import os
import struct
import sys
import zlib

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SIZE = 56                               # le icone a colori: come quelle dei Workbench di oggi
SMALL = 48                              # quella a quattro colori, per schermi piu' piccoli
GREY = 170                              # lo sfondo del Workbench: i bordi si fondono con questo
PENS = np.array([(149, 149, 149), (0, 0, 0), (255, 255, 255), (59, 103, 162)])
COLOURS = 256


def read_png(path):
    """RGBA a 8 bit, non interlacciato: valori da 0 a 1."""
    with open(path, 'rb') as f:
        data = f.read()
    w, h, *kind = struct.unpack('>II5B', data[16:29])
    if data[:8] != b'\x89PNG\r\n\x1a\n' or kind != [8, 6, 0, 0, 0]:
        raise ValueError(f'{path}: serve un PNG RGBA a 8 bit')
    at, packed = 8, b''
    while at < len(data):
        n, name = struct.unpack('>I4s', data[at:at + 8])
        if name == b'IDAT':
            packed += data[at + 8:at + 8 + n]
        at += 12 + n
    raw, out, above = zlib.decompress(packed), np.zeros((h, w * 4), np.uint8), bytearray(w * 4)
    for y in range(h):
        line = y * (w * 4 + 1)
        how, row = raw[line], bytearray(raw[line + 1:line + 1 + w * 4])
        for x in range(w * 4):
            a, b, c = row[x - 4] if x > 3 else 0, above[x], above[x - 4] if x > 3 else 0
            p = a + b - c
            row[x] = (row[x] + (0, a, b, (a + b) // 2,
                                min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2])[how]) & 255
        out[y], above = np.frombuffer(bytes(row), np.uint8), row
    return out.reshape(h, w, 4) / 255


def smaller(p, n):
    """Lanczos, sui colori moltiplicati per l'opacita': niente aloni sul bordo."""
    old = p.shape[0]
    centre = (np.arange(n) + 0.5) * old / n - 0.5
    x = (np.arange(old)[None] - centre[:, None]) * n / old
    k = np.where(np.abs(x) < 3, np.sinc(x) * np.sinc(x / 3), 0)
    k /= k.sum(1, keepdims=True)
    p = np.concatenate([p[..., :3] * p[..., 3:], p[..., 3:]], 2)
    p = np.clip(np.einsum('ai,ijc,bj->abc', k, p, k), 0, 1)
    alpha = p[..., 3:]
    return np.concatenate([np.clip(p[..., :3] / np.maximum(alpha, 1e-6), 0, 1) * (alpha > 0), alpha], 2)


def lit(p):
    """L'icona scelta: il neon si accende, e la sua luce si allarga sulle parti scure."""
    alpha = p[..., 3:]
    glow = p[..., :3] * alpha * (p[..., :3].max(2, keepdims=True) > 0.6)
    glow = np.pad(glow, ((12, 12), (12, 12), (0, 0)))       # la luce non rientra dal lato opposto
    for axis in 0, 1:
        for _ in range(3):
            glow = sum(np.roll(glow, d, axis) for d in range(-4, 5)) / 9
    return np.concatenate([1 - (1 - p[..., :3]) * (1 - np.clip(glow[12:-12, 12:-12] * 0.9, 0, 1)), alpha], 2)


def crisp(p):
    """Rimpicciolire ammorbidisce: qui riflessi e scintille tornano netti."""
    c = p[..., :3] * p[..., 3:]
    near = np.pad(c, ((1, 1), (1, 1), (0, 0)), 'edge')
    soft = (near[:-2, 1:-1] + near[2:, 1:-1] + near[1:-1, :-2] + near[1:-1, 2:] + 2 * c) / 6
    out = np.clip(p[..., :3] + (c - soft) * 0.6, 0, 1)
    return np.concatenate([out, p[..., 3:]], 2)


def states(kind, size=SIZE):
    big = read_png(os.path.join(HERE, 'icons', kind + '.png'))
    out = []
    for p in big, lit(big):
        icon = np.zeros((size, size, 4))
        icon[1:-1, 1:-1] = crisp(smaller(p, size - 2))
        icon[..., 3] = np.clip((icon[..., 3] - 0.03) / 0.95, 0, 1)      # pieno dentro, niente fuori
        icon[icon[..., 3] == 0] = 0
        out.append(np.round(icon * 255).astype(int))
    return out


def on_grey(p):
    a = p[..., 3:] / 255
    return np.round(p[..., :3] * a + GREY * (1 - a)).astype(int)


# ---- quattro colori ----

def four(p, chosen):
    """Un contorno nero; il corpo blu, il ciano e i riflessi bianchi, la spia rossa grigia.
    Nell'icona scelta il blu e il grigio si scambiano."""
    inside = np.pad(p[..., 3] >= 128, 1)
    edge = ~(inside[:-2, 1:-1] & inside[2:, 1:-1] & inside[1:-1, :-2] & inside[1:-1, 2:])
    c = on_grey(p)
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    pens = np.where(g > 165, 2, 3)
    pens = np.where(c.max(2) < 120, 1, pens)
    pens = np.where((r > 150) & (g < 90) & (b < 90), 0, pens)
    if chosen:
        pens = np.array([3, 1, 2, 0])[pens]
    return np.where(inside[1:-1, 1:-1], np.where(edge, 1, pens), 0)


def image(pens):
    planes = b''.join(np.packbits((pens >> n) & 1, axis=1).tobytes() for n in range(2))
    return struct.pack('>5hIBBI', 0, 0, SMALL, SMALL, 2, 1, 3, 0, 0) + planes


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


def palette(colours, n):
    """Taglio mediano: al piu' n colori, ognuno la media di una scatola."""
    boxes = [np.asarray(colours)]
    while len(boxes) < n:
        spread = [np.ptp(b, 0).max() * len(b) ** 0.5 for b in boxes]
        k = int(np.argmax(spread))
        if not spread[k]:
            break
        b = boxes.pop(k)
        b = b[np.argsort(b[:, np.argmax(np.ptp(b, 0))], kind='stable')]
        boxes += [b[:len(b) // 2], b[len(b) // 2:]]
    return np.unique([np.round(b.mean(0)).astype(int) for b in boxes], axis=0)


def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + bytes(len(data) & 1)


def imag(p):
    c, seen = on_grey(p), p[..., 3] >= 128      # meno coperti farebbero un bordo grigio
    colours = palette(c[seen], COLOURS - 1)
    near = np.argmin(((c[:, :, None] - colours[None, None]) ** 2).sum(3), 2)
    pixels = np.where(seen, near + 1, 0).ravel().tolist()       # 0: trasparente
    colours = [GREY] * 3 + colours.ravel().tolist()
    depth = max(1, (len(colours) // 3 - 1).bit_length())
    a, b = bits(pixels, depth), bits(colours, 8)
    return struct.pack('>6BHH', 0, len(colours) // 3 - 1, 3, 1, 1, depth, len(a) - 1, len(b) - 1) + a + b, len(colours)


def argb(p):
    z = zlib.compress(p[..., [3, 0, 1, 2]].astype(np.uint8).tobytes(), 9)
    return struct.pack('>IIH', 1, len(z) - 1, 0) + z


def form(pictures):
    parts = [imag(p) for p in pictures]
    face = struct.pack('>4BH', SIZE - 1, SIZE - 1, 0, 0x11, max(n for _, n in parts) - 1)
    return chunk(b'FORM', b'ICON' + chunk(b'FACE', face) + b''.join(chunk(b'IMAG', d) for d, _ in parts)
                 + b''.join(chunk(b'ARGB', argb(p)) for p in pictures))


# ---- il file ----

def icon(kind):
    pictures = states(kind)
    drawer = kind == 'drawer'
    tool = b'SYS:Utilities/MultiView\0' if kind == 'guide' else b''
    number = {'drawer': 2, 'tool': 3, 'guide': 4}[kind]
    stack = {'drawer': 0, 'tool': 32768, 'guide': 8192}[kind]
    out = struct.pack('>HH', 0xE310, 1)
    out += struct.pack('>I4h3H3IIIHI', 0, 0, 0, SMALL, SMALL, 6, 3, 1, 1, 1, 0, 0, 0, 0, 1)
    out += struct.pack('>BBIIIIIII', number, 0, bool(tool), 0,
                       0x80000000, 0x80000000, drawer, 0, stack)
    if drawer:
        out += struct.pack('>4hBBII5I4HH', 80, 60, 400, 150, 255, 255, 0, 0x0200127F,
                           0, 0, 0, 0, 0, 90, 40, 65535, 65535, 1)
        out += struct.pack('>ii', 0, 0)
    small = states(kind, SMALL)[0]
    out += image(four(small, False)) + image(four(small, True))
    if tool:
        out += struct.pack('>I', len(tool)) + tool
    if drawer:
        out += struct.pack('>IH', 0, 0)
    return out + form(pictures)


if __name__ == '__main__':
    data = icon(sys.argv[1])
    with open(sys.argv[2], 'wb') as f:
        f.write(data)
