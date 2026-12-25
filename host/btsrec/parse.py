# btsrec - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Lettura delle riprese BTS1 e BTS2 (vedi docs/formato.md)."""
import struct
from dataclasses import dataclass, field
from typing import NamedTuple


class AudioBlock(NamedTuple):
    time: float             # secondi dall'inizio della ripresa
    type: int               # tipo AHI (1 = 16 bit mono)
    freq: int               # Hz
    volume: int             # Fixed 16.16, 0x10000 = pieno
    data: bytes             # campioni big endian
    link: int               # ahir_Link: diverso da 0 se accodato a un altro blocco
    position: int = 0x8000  # Fixed 16.16, 0x8000 = centro
    request: int = 0        # indirizzo della richiesta, 0 se non si sa (BTS1)
    port: int = 0           # porta di risposta: distingue i programmi


class Update(NamedTuple):
    """Le parti di riga cambiate rispetto al fotogramma prima."""
    time: float
    rows: list              # (y, x, pixel RGB)


@dataclass
class Recording:
    width: int
    height: int
    audio: list = field(default_factory=list)
    updates: list = field(default_factory=list)
    version: int = 1
    complete: bool = True   # False se la ripresa si e' interrotta prima della fine
    duration: float = 0.0
    frames: int = 0         # fotogrammi ripresi, anche quelli senza modifiche
    lost_frames: int = 0
    blocks: int = 0         # blocchi audio registrati secondo l'Amiga
    lost_blocks: int = 0

    def images(self):
        """Una alla volta (tempo, immagine RGB intera): tutte insieme non stanno in memoria."""
        stride = self.width * 3
        cur = bytearray(stride * self.height)
        for u in self.updates:
            for y, x, px in u.rows:
                at = y * stride + x * 3
                cur[at:at + len(px)] = px
            yield u.time, bytes(cur)


def _align(n, a):
    return (n + a - 1) // a * a


def _load1(d):
    _, width, height, eclock, alen, vlen = struct.unpack_from('>6I', d)
    rec = Recording(width, height)
    i, end = 24, 24 + alen
    while i < end:
        t, typ, freq, vol, length, link = struct.unpack_from('>6I', d, i)
        i += 24
        rec.audio.append(AudioBlock(t / eclock, typ, freq, vol, bytes(d[i:i + length]), link))
        i += _align(length, 4)
    end += vlen
    row = width * 3
    while i < end:
        t, n = struct.unpack_from('>2I', d, i)
        i += 8
        rows = []
        for _ in range(n):
            y, = struct.unpack_from('>I', d, i)
            rows.append((y, 0, d[i + 4:i + 4 + row]))
            i += 4 + _align(row, 4)
        rec.updates.append(Update(t / eclock, rows))
    rec.frames = len(rec.updates)
    rec.blocks = len(rec.audio)
    rec.duration = _last_time(rec)
    return rec


def _load2(d):
    _, version, width, height, eclock = struct.unpack_from('>5I', d)
    if version != 2:
        raise ValueError(f'versione {version} del formato BTS2 non gestita')
    rec = Recording(width, height, version=2, complete=False)
    i = 32
    while i + 8 <= len(d):
        kind, length = struct.unpack_from('>4sI', d, i)
        i += 8
        if i + length > len(d):
            break                       # ripresa interrotta: quello che c'e' prima e' buono
        if kind == b'AUDI':
            t, typ, freq, vol, pos, link, req, port = struct.unpack_from('>8I', d, i)
            rec.audio.append(AudioBlock(t / eclock, typ, freq, vol,
                                        bytes(d[i + 32:i + length]), link, pos, req, port))
        elif kind == b'VIDE':
            rec.updates.append(_update(d, i, eclock, width, height))
        elif kind == b'DONE':
            t, rec.frames, rec.lost_frames, rec.blocks, rec.lost_blocks = \
                struct.unpack_from('>5I', d, i)
            rec.duration = t / eclock
            rec.complete = True
        # gli altri tipi sono di versioni future: si saltano
        i += _align(length, 8)
    if not rec.complete:
        rec.frames = len(rec.updates)
        rec.blocks = len(rec.audio)
        rec.duration = _last_time(rec)
    return rec


def _unpack(d, width):
    """Tratto di riga compresso: vedi pack() in common/bts2.c."""
    out, i = bytearray(), 0
    while i < len(d):
        c = d[i]
        if c < 128:
            out += d[i + 1:i + 4 + c * 3]
            i += 4 + c * 3
        else:
            out += bytes(d[i + 1:i + 4]) * (c - 126)
            i += 4
    if len(out) != width * 3:
        raise ValueError('ripresa danneggiata: riga compressa di lunghezza sbagliata')
    return bytes(out)


def _update(d, i, eclock, width, height):
    t, n = struct.unpack_from('>2I', d, i)
    i += 8
    rows = []
    for _ in range(n):
        y, x, w, packed = struct.unpack_from('>4H', d, i)
        i += 8
        if y >= height or x + w > width:
            raise ValueError('ripresa danneggiata: riga fuori dall\'immagine')
        size = packed or w * 3
        px = d[i:i + size]
        rows.append((y, x, _unpack(px, w) if packed else px))
        i += _align(size, 4)
    return Update(t / eclock, rows)


def _last_time(rec):
    return max([u.time for u in rec.updates[-1:]] + [a.time for a in rec.audio[-1:]], default=0.0)


def load(path):
    with open(path, 'rb') as f:
        d = memoryview(f.read())
    if d[:4] == b'BTS1' and len(d) >= 24:
        return _load1(d)
    if d[:4] == b'BTS2' and len(d) >= 32:
        return _load2(d)
    raise ValueError(f'{path}: non e\' una ripresa di btsrec')
