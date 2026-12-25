# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test del lettore BTS1: file costruiti a mano e ripresa originale."""
import contextlib
import hashlib
import io
import os
import struct
import tempfile
import unittest

from screentape.cli import main
from screentape.mix import mix
from screentape.parse import load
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


def bts2(chunks, width=2, height=2, eclock=100):
    out = struct.pack('>4s4I12x', b'BTS2', 2, width, height, eclock)
    for kind, data in chunks:
        out += struct.pack('>4sI', kind, len(data)) + data + bytes(-len(data) % 8)
    return out


class Bts2(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.path = os.path.join(d.name, 't.dat')
        self.wav = os.path.join(d.name, 't.wav')

    def write(self, data):
        with open(self.path, 'wb') as f:
            f.write(data)
        return self.path

    def run_main(self, *args):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
            try:
                rc = main(args)
            except SystemExit as e:
                rc = e.code
        return rc, err.getvalue()

    def test_last_sound_of_an_interrupted_recording_is_heard(self):
        sound = struct.pack('>8I', 200, 1, 8000, 0x10000, 0x8000, 0, 1, 1) + b'\x20\0' * 32000
        rec = load(self.write(bts2([(b'AUDI', sound)])))
        self.assertFalse(rec.complete)
        self.assertEqual(rec.duration, 6.0)
        self.assertEqual(int((mix(rec)[:, 0] != 0).sum()), 4 * 48000)

    def test_damaged_rows(self):
        def frame(*row, data=bytes(6), n=1):
            return bts2([(b'VIDE', struct.pack('>2I4H', 0, n, *row) + data)])
        good = load(self.write(frame(1, 0, 2, 0)))
        self.assertEqual(len(list(good.images())), 1)
        for bad in (frame(2, 0, 2, 0), frame(0, 1, 2, 0), frame(0, 0, 2, 0, n=2),
                    frame(0, 0, 2, 6), frame(0, 0, 2, 4, data=b'\x05\1\2\3')):
            rec = load(self.write(bad))
            with self.assertRaisesRegex(ValueError, 'danneggiata'):
                list(rec.images())

    def test_mistakes_give_a_message_and_not_a_traceback(self):
        for data in (bts2([], eclock=0) + bts2([(b'DONE', bytes(24))])[32:],
                     bts2([], width=0), bts2([], height=1 << 30),
                     build(2, 2, 100, [(0, 1, 8000, 0x10000, b'\1\2', 0)], [])[:40]):
            rc, err = self.run_main('info', self.write(data))
            self.assertEqual(rc, 1)
            self.assertRegex(err, '^screentape: .*danneggiata')
        self.write(bts2([(b'DONE', struct.pack('>6I', 100, 20, 0, 0, 0, 0))]))
        self.assertEqual(self.run_main('video', '--fps', '0', self.path, self.wav)[0], 2)
        self.assertEqual(self.run_main('video', '--scale', '-1', self.path, self.wav)[0], 2)
        self.assertEqual(self.run_main('audio', '--start', '5', self.path, self.wav)[0], 1)
        self.assertEqual(self.run_main('audio', self.path, self.path)[0], 1)
        self.assertEqual(load(self.path).duration, 1.0)         # non sovrascritta
        self.assertEqual(self.run_main('audio', self.path, self.wav), (0, ''))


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
