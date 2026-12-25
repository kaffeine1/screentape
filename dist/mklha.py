# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Archivio .lha: mklha.py ARCHIVIO DATA CARTELLA

DATA (gg.mm.aaaa) vale per tutti i file, cosi' lo stesso codice da' lo stesso archivio."""
import os
import struct
import sys
import unicodedata
from concurrent.futures import ProcessPoolExecutor

from lh5 import pack


def crc16(data):
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = crc >> 1 ^ (0xA001 if crc & 1 else 0)
    return crc


def squeeze(path):
    with open(path, 'rb') as f:
        data = f.read()
    packed = pack(data)
    return (data, b'-lh5-', packed) if len(packed) < len(data) else (data, b'-lh0-', data)


def member(name, data, method, packed, stamp):
    """Intestazione di livello 0, come LhA per Amiga: attributi 0 = ----rwed."""
    name = unicodedata.normalize('NFC', name).encode('latin-1')       # Catalogs/français
    body = method + struct.pack('<IIIBBB', len(packed), len(data), stamp, 0, 0, len(name))
    body += name + struct.pack('<H', crc16(data))
    return bytes([len(body), sum(body) & 255]) + body + packed


def main(archive, date, root):
    d, m, y = map(int, date.split('.'))
    stamp = ((y - 1980) << 9 | m << 5 | d) << 16 | 12 << 11
    files = sorted(os.path.relpath(os.path.join(p, f), root)
                   for p, _, names in os.walk(root) for f in names)
    with open(archive, 'wb') as out, ProcessPoolExecutor(4) as pool:
        done = pool.map(squeeze, [os.path.join(root, f) for f in files])
        for f, (data, method, packed) in zip(files, done):
            out.write(member(f.replace(os.sep, '/'), data, method, packed, stamp))
        out.write(b'\0')


if __name__ == '__main__':
    main(*sys.argv[1:])
