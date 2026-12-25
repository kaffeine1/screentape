# btsrec - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test del lettore BTS1: file costruiti a mano e ripresa originale."""
import hashlib
import os
import struct
import tempfile
import unittest

from btsrec.parse import load
from tests.sample import sample


def pad4(b):
    return b + bytes(-len(b) % 4)


def build(width, height, eclock, audio, frames, magic=b'BTS1'):
    """audio: (tick, tipo, Hz, volume, dati, link); frames: (tick, {riga: rgb})."""
    a = b''.join(struct.pack('>6I', t, ty, hz, vol, len(d), link) + pad4(d)
                 for t, ty, hz, vol, d, link in audio)
    v = b''.join(struct.pack('>2I', t, len(rows))
                 + b''.join(struct.pack('>I', r) + pad4(px) for r, px in rows.items())
                 for t, rows in frames)
    return magic + struct.pack('>5I', width, height, eclock, len(a), len(v)) + a + v


class Synthetic(unittest.TestCase):
    def load_bytes(self, data):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 't.dat')
            with open(path, 'wb') as f:
                f.write(data)
            return load(path)

    def test_only_changed_rows_are_updated(self):
        # larghezza 1: 3 byte per riga, quindi serve l'allineamento a 4
        rec = self.load_bytes(build(1, 2, 100, [], [
            (0, {0: b'abc', 1: b'def'}),
            (50, {1: b'xyz'}),
            (100, {}),
        ]))
        self.assertEqual(list(rec.images()),
                         [(0.0, b'abcdef'), (0.5, b'abcxyz'), (1.0, b'abcxyz')])
        self.assertEqual([len(u.rows) for u in rec.updates], [2, 1, 0])

    def test_audio_blocks_with_unaligned_length(self):
        rec = self.load_bytes(build(1, 1, 100, [
            (10, 1, 22050, 0x10000, b'\x01\x02\x03\x04\x05\x06', 0),
            (20, 0, 8000, 0x8000, b'\x07', 0x1234),
        ], []))
        first, second = rec.audio
        self.assertEqual(first, (0.1, 1, 22050, 0x10000, b'\x01\x02\x03\x04\x05\x06', 0, 0x8000, 0, 0))
        self.assertEqual(second, (0.2, 0, 8000, 0x8000, b'\x07', 0x1234, 0x8000, 0, 0))

    def test_wrong_magic(self):
        with self.assertRaises(ValueError):
            self.load_bytes(build(1, 1, 100, [], [], magic=b'NOPE'))


class Sample(unittest.TestCase):
    """La ripresa del 25.12.2026 deve dare sempre lo stesso risultato."""

    @classmethod
    def setUpClass(cls):
        cls.rec = sample()

    def test_video(self):
        rec = self.rec
        self.assertEqual((rec.width, rec.height), (394, 295))
        self.assertEqual(rec.frames, 390)
        self.assertEqual(sum(bool(u.rows) for u in rec.updates), 43)
        h = hashlib.sha256()
        for _, rgb in rec.images():
            h.update(rgb)
        self.assertEqual(h.hexdigest(),
                         'e237cf8d0861c8278e65039d9162d388739df0a33767ae12f84e6f20218fd248')

    def test_audio(self):
        audio = self.rec.audio
        self.assertEqual(len(audio), 13)
        self.assertEqual({(a.type, a.freq, a.volume) for a in audio}, {(1, 22050, 0x10000)})
        self.assertEqual(hashlib.sha256(b''.join(a.data for a in audio)).hexdigest(),
                         '94025feb7c3362e3134cf25a8db25fb9d5b884c08b33051c281f21d47de0e0e4')


if __name__ == '__main__':
    unittest.main()
