# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""La ripresa originale, che e' nel repository ma non nell'archivio di `make dist`, e pezzi per
costruirne altre."""
import os
import struct
import unittest

from screentape.parse import load

SAMPLE = os.path.join(os.path.dirname(__file__), 'samples', 'natale.dat')
CLOCK = 709379


def sample():
    if not os.path.exists(SAMPLE):
        raise unittest.SkipTest('manca tests/samples/natale.dat')
    return load(SAMPLE)


def audi(t, data, request=0x100, link=0, freq=8000, typ=1, vol=0x10000, pos=0x8000):
    return b'AUDI', struct.pack('>8I', round(t * CLOCK), typ, freq, vol, pos, link, request, 1) + data


def vide(t, rows):
    """rows: (y, x, dati RGB), non compressi."""
    body = b''.join(struct.pack('>4H', y, x, len(px) // 3, 0) + px + bytes(-len(px) % 4) for y, x, px in rows)
    return b'VIDE', struct.pack('>2I', round(t * CLOCK), len(rows)) + body


def done(seconds, frames):
    return b'DONE', struct.pack('>6I', round(seconds * CLOCK), frames, 0, 0, 0, 0)


def song(rnd, base):
    """Un programma che suona blocchi legati, con imprevisti: pause, tagli, blocchi persi."""
    typ = int(rnd.choice([0, 1, 2, 3, 8, 10]))
    size = {0: 1, 1: 2, 2: 2, 3: 4, 8: 4, 10: 8}[typ]
    freq, speed = int(rnd.choice([8000, 11025, 22050, 44100])), rnd.uniform(0.99, 1.01)
    t, link, out, n = rnd.random(), 0, [], int(rnd.integers(500, 6000))
    for i in range(int(rnd.integers(5, 12 * freq // n + 6))):
        request = base + i % 2
        if rnd.random() > 0.03:
            out.append((t, audi(t, rnd.bytes(n * size), request, link, freq, typ,
                                int(rnd.integers(0, 0x10001)), int(rnd.integers(0, 0x10001)))))
        link = request
        t += n / (freq * speed) + rnd.random() * 0.004
        if rnd.random() < 0.05:
            t += rnd.uniform(-0.5, 1) * n / freq
    return out
