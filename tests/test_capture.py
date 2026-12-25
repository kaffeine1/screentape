# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Il ciclo di ripresa e la scrittura veri, con orologio e disco simulati."""
import os
import re
import shutil
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'amiga', 'src')
COMMON = os.path.join(HERE, '..', 'common')
CC = shutil.which(os.environ.get('CC', 'cc'))


def source(name):
    with open(os.path.join(SRC, name)) as f:
        return f.read()


@unittest.skipUnless(CC, 'compilatore C non trovato')
class Capture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        d = tempfile.TemporaryDirectory()
        cls.addClassCleanup(d.cleanup)
        writer = re.sub(r'^#include.*\n', '', source('writer.c'), flags=re.M)
        # qui i puntatori hanno 64 bit
        writer, n = re.subn(r'\(LONG\)run\b', '(long)run', writer)
        assert n == 1
        capture = re.search(r'^static ULONG capture\(.*?^}\n', source('main.c'), re.M | re.S)
        for name, text in ('writer.inc', writer), ('capture.inc', capture.group()):
            with open(os.path.join(d.name, name), 'w') as f:
                f.write(text)
        cls.exe = os.path.join(d.name, 'sim')
        subprocess.run([CC, '-O1', '-Wall', '-Werror', '-I', d.name, '-I', COMMON, '-o', cls.exe,
                        os.path.join(HERE, 'capture_sim.c'), os.path.join(COMMON, 'ring.c')],
                       check=True)

    def run_sim(self, frame_ms, frame_kb, disk_kb, audio, seconds, disk_size=1 << 31):
        args = frame_ms, frame_kb, disk_kb, audio, seconds, disk_size
        r = subprocess.run([self.exe, *map(str, args)], check=True, capture_output=True, text=True)
        *out, largest, self.error, size, right = map(int, r.stdout.split())
        # mai oltre 64 KB insieme: certi dischi sbagliano le scritture piu' grandi
        self.assertLessEqual(largest, 65536)
        self.assertEqual(size, right)
        self.assertEqual(self.error != 0, disk_size < 1 << 31)
        self.size = size
        return out

    def test_fast_frames_keep_the_rate(self):
        for audio in 0, 1:
            frames, lost, lost_audio, _ = self.run_sim(20, 10, 650, audio, 60)
            self.assertAlmostEqual(frames, 1200, delta=2)
            self.assertEqual((lost, lost_audio), (0, 0))

    def test_slow_frames_with_music_reach_the_disk(self):
        # il disco basta: niente si deve perdere, nemmeno con fotogrammi piu' lenti della cadenza
        for ms, kb, disk in (200, 60, 650), (200, 100, 5000), (70, 100, 5000), (250, 300, 5000):
            with self.subTest(ms=ms, kb=kb, disk=disk):
                frames, lost, lost_audio, sleeps = self.run_sim(ms, kb, disk, 1, 300)
                self.assertEqual((lost, lost_audio), (0, 0))
                self.assertGreater(frames, 300 / (ms / 1000) * 0.75)
                # e agli altri programmi resta sempre un po' di CPU
                self.assertGreaterEqual(sleeps, frames - 1)

    def test_full_disk_leaves_only_what_is_right(self):
        # anche con fotogrammi piu' grandi di tutti i pacchetti insieme
        for kb in 10, 300, 2500:
            for full in 1000000, 5000001:
                with self.subTest(kb=kb, full=full):
                    self.run_sim(100, kb, 2000, 1, 120, full)
                    self.assertEqual(self.error, 221)
                    self.assertGreater(self.size, full - 65536 - 1)

    def test_disk_too_slow_loses_frames_before_sound(self):
        _, lost, lost_audio, _ = self.run_sim(40, 100, 700, 1, 120)
        self.assertGreater(lost, 0)
        self.assertEqual(lost_audio, 0)


if __name__ == '__main__':
    unittest.main()
