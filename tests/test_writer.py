# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""common/*.c, the same code that runs on the Amiga, compiled for the Mac."""
import ctypes
import os
import random
import shutil
import subprocess
import tempfile
import unittest

from screentape.parse import load
from tests.sample import SAMPLE, sample

HERE = os.path.dirname(os.path.abspath(__file__))
COMMON = os.path.join(HERE, '..', 'common')
CC = shutil.which(os.environ.get('CC', 'cc'))
U32 = ctypes.c_uint32
AUDI, VIDE = 0x41554449, 0x56494445


class Ring(ctypes.Structure):
    _fields_ = [('buf', ctypes.c_void_p), ('cap', U32), ('head', U32), ('tail', U32),
                ('used', U32), ('lost', U32), ('peak', U32)]


@unittest.skipUnless(CC, 'compilatore C non trovato')
class Writer(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.dir.cleanup)
        locks = os.path.join(cls.dir.name, 'locks.c')
        with open(locks, 'w') as f:
            f.write('void ring_test_lock(void) {}\nvoid ring_test_unlock(void) {}\n')
        so = os.path.join(cls.dir.name, 'common.so')
        cls.flags = ['-Wall', '-Wextra', '-Werror', '-I', COMMON]
        cls.sources = [os.path.join(COMMON, n) for n in ('bts2.c', 'ring.c')]
        subprocess.run([CC, '-shared', '-fPIC', '-Wno-missing-prototypes', *cls.flags,
                        '-o', so, *cls.sources, locks], check=True)
        cls.lib = ctypes.CDLL(so)
        for name, res in (('bts_frame', U32), ('bts_frame_max', U32), ('ring_peek', U32),
                          ('ring_reserve', ctypes.c_void_p)):
            getattr(cls.lib, name).restype = res

    def ring(self, cap):
        r, self.mem = Ring(), ctypes.create_string_buffer(cap + 8)
        self.lib.ring_init(ctypes.byref(r), self.mem, U32(cap))
        return r

    def reserve(self, r, n):
        return self.lib.ring_reserve(ctypes.byref(r), U32(n))

    def take(self, r, limit=1 << 30):
        run = ctypes.c_void_p()
        n = self.lib.ring_peek(ctypes.byref(r), ctypes.byref(run), U32(limit))
        data = ctypes.string_at(run, n)
        self.lib.ring_release(ctypes.byref(r), U32(n))
        return data

    def parse(self, data):
        path = os.path.join(self.dir.name, 't.dat')
        with open(path, 'wb') as f:
            f.write(data)
        return load(path)

    def header(self, w, h, eclock):
        head = ctypes.create_string_buffer(32)
        self.lib.bts_header(head, w, h, eclock)
        return head.raw

    def done(self, *values):
        out = ctypes.create_string_buffer(32)
        self.lib.bts_done(out, *values)
        return out.raw

    def original_as_bts2(self):
        """The original recording passed through the Amiga code, with a buffer barely large enough."""
        rec = sample()
        w, h, eclock = rec.width, rec.height, 709379
        biggest = self.lib.bts_frame_max(w, h)
        ring = self.ring((biggest + 8 + 7) // 8 * 8 * 2)
        out = [self.header(w, h, eclock)]
        for b in rec.audio:
            p = self.reserve(ring, 32 + len(b.data))
            self.lib.bts_audio_head(ctypes.c_void_p(p), round(b.time * eclock), b.type, b.freq,
                                    b.volume, b.position, b.link, 0x1000, 0x2000)
            ctypes.memmove(p + 32, bytes(b.data), len(b.data))
            self.lib.ring_commit(ctypes.c_void_p(p), U32(AUDI))
            out.append(self.take(ring))
        prev = bytes(w * h * 3)
        for t, rgb in rec.images():
            p = self.reserve(ring, biggest)
            self.assertTrue(p)
            n = self.lib.bts_frame(ctypes.c_void_p(p), round(t * eclock), rgb, prev, w, h)
            if n:
                self.lib.ring_shrink(ctypes.byref(ring), ctypes.c_void_p(p), U32(n))
                self.lib.ring_commit(ctypes.c_void_p(p), U32(VIDE))
            else:
                self.lib.ring_cancel(ctypes.byref(ring), ctypes.c_void_p(p))
            prev = rgb
            out.append(self.take(ring))
        self.assertEqual(ring.used, 0)
        out.append(self.done(20 * eclock, rec.frames, 0, len(rec.audio), 0))
        return rec, b''.join(out)

    def test_original_recording_survives_the_new_format(self):
        old, data = self.original_as_bts2()
        new = self.parse(data)
        self.assertTrue(new.complete)
        self.assertEqual((new.width, new.height, new.frames, new.duration),
                         (old.width, old.height, 390, 20.0))
        self.assertEqual([(a.type, a.freq, a.volume, a.data, a.link, a.position)
                          for a in new.audio],
                         [(a.type, a.freq, a.volume, a.data, a.link, a.position)
                          for a in old.audio])
        self.assertEqual({(a.request, a.port) for a in new.audio}, {(0x1000, 0x2000)})
        images = [rgb for (_, rgb), u in zip(old.images(), old.updates) if u.rows]
        self.assertEqual([rgb for _, rgb in new.images()], images)
        self.assertLess(len(data), os.path.getsize(SAMPLE))

    def test_cut_file_keeps_what_is_before_the_cut(self):
        _, data = self.original_as_bts2()
        whole = self.parse(data)
        for cut in 33, 40, 5000, len(data) // 2, len(data) - 1:
            rec = self.parse(data[:cut])
            self.assertFalse(rec.complete)
            self.assertEqual(rec.audio, whole.audio[:len(rec.audio)])
            self.assertEqual(rec.updates, whole.updates[:len(rec.updates)])

    def test_random_frames(self):
        rnd = random.Random(1)
        for w, h in (1, 1), (2, 3), (5, 4), (17, 9), (600, 3):
            prev = bytes(w * h * 3)
            out, images = [self.header(w, h, 100)], []
            biggest = self.lib.bts_frame_max(w, h)
            for t in range(60):
                cur = bytearray(prev)
                for _ in range(rnd.choice((0, 1, 3, w * h * 3))):
                    cur[rnd.randrange(len(cur))] = rnd.randrange(256)
                if rnd.random() < 0.5:          # equal runs, also longer than 129
                    a = rnd.randrange(w * h)
                    b = rnd.randrange(a, w * h) + 1
                    cur[a * 3:b * 3] = bytes(rnd.randrange(256) for _ in range(3)) * (b - a)
                cur = bytes(cur)
                buf = ctypes.create_string_buffer(biggest + 8)
                buf[biggest:] = b'GUARDIAN'
                n = self.lib.bts_frame(buf, t, cur, prev, w, h)
                self.assertEqual(buf.raw[biggest:], b'GUARDIAN')
                self.assertEqual(n == 0, cur == prev)
                if n:
                    out.append(VIDE.to_bytes(4, 'big') + n.to_bytes(4, 'big') + buf.raw[:n]
                               + bytes(-n % 8))
                    images.append((t / 100, cur))
                prev = cur
            self.assertEqual(list(self.parse(b''.join(out)).images()), images)

    def test_flat_rows_become_small(self):
        w, h = 392, 309
        out = ctypes.create_string_buffer(self.lib.bts_frame_max(w, h))
        n = self.lib.bts_frame(out, 0, b'\x55\x66\x77' * (w * h), bytes(w * h * 3), w, h)
        self.assertEqual(n, 8 + h * (8 + 16))       # 392 = 129 + 129 + 129 + 5: 4 groups

    def test_ring_full_empty_and_wrap(self):
        r = self.ring(64)
        a, b = self.reserve(r, 8), self.reserve(r, 20)      # 16 + 32
        self.assertIsNone(self.reserve(r, 9))               # 16 left
        self.assertEqual((r.used, r.lost), (48, 1))
        self.lib.ring_commit(ctypes.c_void_p(b), U32(2))
        self.assertEqual(self.take(r), b'')                 # the first is not ready
        self.lib.ring_commit(ctypes.c_void_p(a), U32(1))
        self.assertEqual(len(self.take(r, 16)), 16)         # at most 16 at a time
        self.assertEqual(len(self.take(r, 16)), 32)         # but never less than one chunk
        c = self.reserve(r, 30)                             # no room at the end: back to the start
        self.assertEqual(c, ctypes.addressof(self.mem) + 8)
        self.lib.ring_commit(ctypes.c_void_p(c), U32(3))
        self.assertEqual(self.take(r)[:8], bytes((0, 0, 0, 3, 0, 0, 0, 30)))
        self.assertEqual(r.used, 0)

    def test_ring_cancel_and_shrink_at_the_edge(self):
        r = self.ring(64)
        self.lib.ring_commit(ctypes.c_void_p(self.reserve(r, 24)), U32(1))
        self.lib.ring_commit(ctypes.c_void_p(self.reserve(r, 8)), U32(1))
        self.take(r, 32)                                    # head at 32, tail at 48
        for _ in range(3):
            p = self.reserve(r, 24)
            self.lib.ring_cancel(ctypes.byref(r), ctypes.c_void_p(p))
        p = self.reserve(r, 24)
        self.lib.ring_shrink(ctypes.byref(r), ctypes.c_void_p(p), U32(3))
        self.lib.ring_commit(ctypes.c_void_p(p), U32(7))
        self.assertEqual(len(self.take(r)), 16)
        self.assertEqual(self.take(r)[:8], bytes((0, 0, 0, 7, 0, 0, 0, 3)))
        self.assertEqual((r.used, r.lost), (0, 0))

    def test_empty_ring_takes_a_chunk_larger_than_half(self):
        r = self.ring(64)
        for n in (8, 40, 24, 56, 16, 48) * 5:
            p = self.reserve(r, n)
            self.assertTrue(p)
            self.lib.ring_commit(ctypes.c_void_p(p), U32(1))
            self.assertEqual(len(self.take(r)), n + 8)
        self.assertEqual((r.used, r.lost), (0, 0))

    def test_lengths_that_would_wrap_around(self):
        r = self.ring(64)
        for n in 0xffffffff, 0xfffffff8, 0xfffffff0, 0x80000000, 57:
            self.assertIsNone(self.reserve(r, n))
        self.assertTrue(self.reserve(r, 56))                # exactly full

    def test_ring_with_real_threads(self):
        exe = os.path.join(self.dir.name, 'threads')
        subprocess.run([CC, '-O2', '-fsanitize=thread', *self.flags, '-o', exe,
                        os.path.join(HERE, 'ring_threads.c'), self.sources[1], '-lpthread'],
                       check=True)
        r = subprocess.run([exe], capture_output=True, text=True, timeout=120)
        self.assertEqual((r.returncode, r.stdout, r.stderr), (0, '', ''))


if __name__ == '__main__':
    unittest.main()
