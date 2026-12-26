# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reading of BTS1 and BTS2 recordings (see docs/format.md)."""
import struct
from dataclasses import dataclass, field
from typing import NamedTuple

from .mix import sound_end

BROKEN = 'damaged recording'


class AudioBlock(NamedTuple):
    time: float             # seconds from the start of the recording
    type: int               # AHI type (1 = 16 bit mono)
    freq: int               # Hz
    volume: int             # Fixed 16.16, 0x10000 = full
    data: bytes             # big endian samples, or a view of the file
    link: int               # ahir_Link: not 0 if queued after another block
    position: int = 0x8000  # Fixed 16.16, 0x8000 = centre
    request: int = 0        # address of the request, 0 if not known (BTS1)
    port: int = 0           # reply port: tells the programs apart


class Update(NamedTuple):
    """The parts of rows that changed since the frame before."""
    time: float
    rows: list              # (y, x, RGB pixels); in BTS2 a Rows, which reads them from the file


@dataclass
class Recording:
    width: int
    height: int
    audio: list = field(default_factory=list)
    updates: list = field(default_factory=list)
    version: int = 1
    complete: bool = True   # False if the recording was cut short before the end
    duration: float = 0.0
    frames: int = 0         # frames recorded, including those without changes
    lost_frames: int = 0
    blocks: int = 0         # audio blocks recorded according to the Amiga
    lost_blocks: int = 0

    def images(self):
        """One at a time (time, whole RGB picture): all together they do not fit in memory."""
        stride = self.width * 3
        cur = bytearray(stride * self.height)
        for u in self.updates:
            for y, x, px in u.rows:
                at = y * stride + x * 3
                if y >= self.height or x * 3 + len(px) > stride:
                    raise ValueError(f'{BROKEN}: a row outside the picture')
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
        rec.audio.append(AudioBlock(t / eclock, typ, freq, vol, d[i:i + length], link))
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
        raise ValueError(f'version {version} of the BTS2 format is not supported')
    rec = Recording(width, height, version=2, complete=False)
    i = 32
    while i + 8 <= len(d):
        kind, length = struct.unpack_from('>4sI', d, i)
        i += 8
        if i + length > len(d):
            break                       # recording cut short: what comes before is good
        if kind == b'AUDI':
            t, typ, freq, vol, pos, link, req, port = struct.unpack_from('>8I', d, i)
            rec.audio.append(AudioBlock(t / eclock, typ, freq, vol,
                                        d[i + 32:i + length], link, pos, req, port))
        elif kind == b'VIDE':
            t, n = struct.unpack_from('>2I', d, i)
            rec.updates.append(Update(t / eclock, Rows(d[i + 8:i + length], n)))
        elif kind == b'DONE':
            t, rec.frames, rec.lost_frames, rec.blocks, rec.lost_blocks = \
                struct.unpack_from('>5I', d, i)
            rec.duration = t / eclock
            rec.complete = True
        # the other types are from future versions: they are skipped
        i += _align(length, 8)
    if not rec.complete:
        rec.frames = len(rec.updates)
        rec.blocks = len(rec.audio)
        rec.duration = _last_time(rec)
    return rec


def _unpack(d, width):
    """Packed run of a row: see pack() in common/bts2.c."""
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
        raise ValueError(f'{BROKEN}: a packed row of the wrong length')
    return bytes(out)


class Rows:
    """The rows of a BTS2 frame, read from the file only when needed: already unpacked, ten
    minutes of a window that changes completely would take several GB."""

    def __init__(self, d, n):
        self.d, self.n = d, n

    def __len__(self):
        return self.n

    def __eq__(self, other):
        return list(self) == list(other)

    def __iter__(self):
        d, i = self.d, 0
        for _ in range(self.n):
            if i + 8 > len(d):
                raise ValueError(f'{BROKEN}: an incomplete frame')
            y, x, w, packed = struct.unpack_from('>4H', d, i)
            i += 8
            size = packed or w * 3
            px = d[i:i + size]
            if len(px) != size:
                raise ValueError(f'{BROKEN}: an incomplete frame')
            yield y, x, _unpack(px, w) if packed else px
            i += _align(size, 4)


def _last_time(rec):
    """Without DONE: the last picture or the end of the last sound."""
    return max([u.time for u in rec.updates[-1:]] + [sound_end(rec.audio)])


def load(path):
    with open(path, 'rb') as f:
        d = memoryview(f.read())
    for magic, size, read in (b'BTS1', 24, _load1), (b'BTS2', 32, _load2):
        if d[:4] == magic and len(d) >= size:
            try:
                rec = read(d)
            except (struct.error, ZeroDivisionError):
                raise ValueError(f'{path}: {BROKEN}, or incomplete') from None
            if not (0 < rec.width < 32768 and 0 < rec.height < 32768):
                raise ValueError(f'{path}: {BROKEN}: a picture of {rec.width}x{rec.height}')
            return rec
    raise ValueError(f'{path}: not a recording of ScreenTape')
