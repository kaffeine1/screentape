# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Esegue patch.c, stub.s e audio.c veri su un 68040 emulato (tests/m68k).

Serve qemu-system-m68k e il programma di prova gia' compilato: `make check`.
"""
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

EXE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build', 'test_patch')
QEMU = shutil.which('qemu-system-m68k')
BASE = 0x10000


def relocate(exe, base):
    """Carica un eseguibile hunk come farebbe LoadSeg(), tutto di seguito."""
    pos = 0

    def u32():
        nonlocal pos
        pos += 4
        return struct.unpack('>I', exe[pos - 4:pos])[0]

    if u32() != 0x3f3 or u32() != 0:
        raise ValueError('non e\' un eseguibile hunk')
    u32()
    first, last = u32(), u32()
    sizes = [(u32() & 0x3fffffff) * 4 for _ in range(first, last + 1)]
    starts = [base + sum(sizes[:i]) for i in range(len(sizes))]
    mem = bytearray(sum(sizes))
    hunk = 0
    while pos < len(exe):
        kind = u32() & 0x3fffffff
        if kind in (0x3e9, 0x3ea):                      # CODE, DATA
            n = u32() * 4
            at = starts[hunk] - base
            mem[at:at + n] = exe[pos:pos + n]
            pos += n
        elif kind == 0x3eb:                             # BSS
            u32()
        elif kind == 0x3ec:                             # RELOC32
            while n := u32():
                target = starts[u32()]
                for _ in range(n):
                    at = starts[hunk] - base + u32()
                    v, = struct.unpack('>I', mem[at:at + 4])
                    mem[at:at + 4] = struct.pack('>I', v + target)
        elif kind == 0x3f0:                             # SYMBOL
            while n := u32():
                pos += n * 4 + 4
        elif kind == 0x3f1:                             # DEBUG
            pos += u32() * 4
        elif kind == 0x3f2:                             # END
            hunk += 1
        else:
            raise ValueError(f'hunk {kind:#x} non gestito')
    return bytes(mem)


@unittest.skipUnless(QEMU, 'qemu-system-m68k non installato')
@unittest.skipUnless(os.path.exists(EXE), 'manca build/test_patch: usa make check')
class Patch(unittest.TestCase):
    def test_on_emulated_68040(self):
        with open(EXE, 'rb') as f:
            image = relocate(f.read(), BASE)
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'image.bin')
            with open(path, 'wb') as f:
                f.write(image)
            r = subprocess.run(
                [QEMU, '-M', 'virt', '-cpu', 'm68040', '-m', '16', '-display', 'none',
                 '-monitor', 'none', '-serial', 'stdio', '-no-reboot',
                 '-device', f'loader,file={path},addr={BASE:#x},force-raw=on',
                 '-device', f'loader,addr={BASE:#x},cpu-num=0'],
                stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30)
        self.assertNotIn('FAIL', r.stdout, r.stdout)
        self.assertIn('RESULT OK', r.stdout, r.stdout + r.stderr)


if __name__ == '__main__':
    unittest.main()
