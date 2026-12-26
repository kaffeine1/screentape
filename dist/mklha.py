# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
""".lha archive: mklha.py ARCHIVE DATE DRAWER

DATE (dd.mm.yyyy) is used for all the files, so the same code gives the same archive."""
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
    """Level 0 header, like LhA for the Amiga: attributes 0 = ----rwed."""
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
