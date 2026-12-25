"""common/bts1.c, lo stesso codice che gira sull'Amiga, compilato per il Mac."""
import ctypes
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

from btsrec.parse import load

HERE = os.path.dirname(os.path.abspath(__file__))
COMMON = os.path.join(HERE, '..', 'common')
SAMPLE = os.path.join(HERE, 'samples', 'natale.dat')
CC = shutil.which(os.environ.get('CC', 'cc'))
U32 = ctypes.c_uint32


class Audio(ctypes.Structure):
    _fields_ = [('buf', ctypes.c_void_p), ('cap', U32), ('used', U32),
                ('blocks', U32), ('lost', U32)]


@unittest.skipUnless(CC, 'compilatore C non trovato')
class Writer(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.dir.cleanup)
        so = os.path.join(cls.dir.name, 'bts1.so')
        subprocess.run([CC, '-shared', '-fPIC', '-Wall', '-Wextra', '-Werror', '-I', COMMON,
                        '-o', so, os.path.join(COMMON, 'bts1.c')], check=True)
        cls.lib = ctypes.CDLL(so)
        cls.lib.bts_frame.restype = cls.lib.bts_frame_max.restype = U32

    def frame(self, tick, cur, prev, w, h):
        out = ctypes.create_string_buffer(self.lib.bts_frame_max(w, h))
        n = self.lib.bts_frame(out, U32(tick), cur, prev, w, h)
        self.assertLessEqual(n, len(out))
        return out.raw[:n]

    def test_original_recording_is_rebuilt_byte_for_byte(self):
        with open(SAMPLE, 'rb') as f:
            original = f.read()
        eclock, alen, vlen = struct.unpack('>3I', original[12:24])
        rec = load(SAMPLE)
        w, h = rec.width, rec.height

        head = ctypes.create_string_buffer(24)
        self.lib.bts_header(head, w, h, eclock, alen, vlen)
        self.assertEqual(head.raw, original[:24])

        prev, video = bytes(w * h * 3), []
        for f in rec.frames:
            video.append(self.frame(round(f.time * eclock), f.rgb, prev, w, h))
            prev = f.rgb
        rebuilt = b''.join(video)
        # Il prototipo lasciava a caso i byte di allineamento: 394*3 ne ha 2 per riga.
        self.assertEqual(self.without_padding(rebuilt, w), self.without_padding(
            original[24 + alen:24 + alen + vlen], w))

    @staticmethod
    def without_padding(v, w):
        out, i, row = [], 0, w * 3
        while i < len(v):
            n, = struct.unpack('>I', v[i + 4:i + 8])
            out.append(v[i:i + 8])
            i += 8
            for _ in range(n):
                out.append(v[i:i + 4 + row])
                i += 4 + (row + 3) // 4 * 4
        return b''.join(out)

    def test_frame_max_is_reached_when_everything_changes(self):
        for w, h in (1, 1), (2, 3), (4, 5), (394, 295):
            n = w * h * 3
            self.assertEqual(len(self.frame(0, b'\1' * n, bytes(n), w, h)),
                             self.lib.bts_frame_max(w, h))

    def reserve(self, a, n):
        off = U32(0xdead)
        ok = self.lib.bts_audio_reserve(ctypes.byref(a), U32(n), ctypes.byref(off))
        return off.value if ok else None

    def test_audio_reservations_do_not_overlap(self):
        a = Audio(None, 100, 0, 0, 0)
        self.assertEqual(self.reserve(a, 5), 0)         # 24 + 8
        self.assertEqual(self.reserve(a, 4), 32)        # 24 + 4
        self.assertEqual(self.reserve(a, 17), None)     # 24 + 20 > 40
        self.assertEqual(self.reserve(a, 16), 60)       # esattamente pieno
        self.assertEqual(self.reserve(a, 1), None)
        self.assertEqual((a.used, a.blocks, a.lost), (100, 3, 2))

    def test_audio_length_that_would_overflow(self):
        a = Audio(None, 100, 0, 0, 0)
        for n in 0xffffffff, 0xfffffffd, 0xffffffe8, 0x80000000:
            self.assertIsNone(self.reserve(a, n))
        self.assertEqual((a.used, a.lost), (0, 4))


if __name__ == '__main__':
    unittest.main()
