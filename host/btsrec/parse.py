"""Lettura del formato BTS1 (vedi docs/formato.md)."""
import struct
from typing import NamedTuple

MAGIC = 0x42545331  # 'BTS1'


class AudioBlock(NamedTuple):
    time: float    # secondi dall'inizio della ripresa
    type: int      # tipo AHI (1 = 16 bit mono)
    freq: int      # Hz
    volume: int    # Fixed 16.16, 0x10000 = pieno
    data: bytes    # campioni big endian
    link: int      # ahir_Link: diverso da 0 se accodato a un altro blocco


class Frame(NamedTuple):
    time: float
    rgb: bytes     # immagine intera, 3 byte per pixel
    changed: int   # righe cambiate dal fotogramma prima


class Recording(NamedTuple):
    width: int
    height: int
    audio: list
    frames: list


def _align4(n):
    return (n + 3) // 4 * 4


def load(path):
    with open(path, 'rb') as f:
        d = f.read()
    magic, width, height, eclock, alen, vlen = struct.unpack('>6I', d[:24])
    if magic != MAGIC:
        raise ValueError(f'{path}: non e\' un file BTS1')
    a = d[24:24 + alen]
    v = d[24 + alen:24 + alen + vlen]

    audio = []
    i = 0
    while i < alen:
        t, typ, freq, vol, length, link = struct.unpack('>6I', a[i:i + 24])
        audio.append(AudioBlock(t / eclock, typ, freq, vol, a[i + 24:i + 24 + length], link))
        i += 24 + _align4(length)

    frames = []
    row = width * 3
    cur = bytearray(row * height)
    i = 0
    while i < vlen:
        t, n = struct.unpack('>2I', v[i:i + 8])
        i += 8
        for _ in range(n):
            r, = struct.unpack('>I', v[i:i + 4])
            cur[r * row:(r + 1) * row] = v[i + 4:i + 4 + row]
            i += 4 + _align4(row)
        frames.append(Frame(t / eclock, bytes(cur), n))
    return Recording(width, height, audio, frames)
