# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Prova completa: dalla ripresa originale all'MP4."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

import numpy as np

from screentape.parse import AudioBlock, Recording, Update
from screentape.render import render
from tests.sample import sample


def ffmpeg(*args):
    return subprocess.run(['ffmpeg', '-loglevel', 'error', *args, '-'],
                          check=True, capture_output=True).stdout


@unittest.skipUnless(shutil.which('ffmpeg') and shutil.which('ffprobe'), 'ffmpeg non installato')
class Render(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.dir = d.name
        self.out = os.path.join(d.name, 'out.mp4')

    def probe(self):
        r = subprocess.run(['ffprobe', '-v', 'error', '-of', 'json', '-show_streams', self.out],
                           check=True, capture_output=True)
        return {s['codec_type']: s for s in json.loads(r.stdout)['streams']}

    def test_original_recording(self):
        render(sample(), self.out, end=5)
        self.assertEqual(os.listdir(self.dir), ['out.mp4'])
        s = self.probe()
        self.assertEqual((s['video']['width'], s['video']['height']), (1182, 886))
        self.assertAlmostEqual(float(s['video']['duration']), 5, delta=0.05)
        self.assertAlmostEqual(float(s['audio']['duration']), 5, delta=0.05)
        self.assertEqual(s['audio']['channels'], 2)

    def test_large_and_odd_window(self):
        rec = Recording(801, 601, updates=[Update(0.0, [(0, 0, b'\xff' * 3)])], duration=0.5)
        render(rec, self.out)
        s = self.probe()
        self.assertEqual((s['video']['width'], s['video']['height']), (802, 602))

    def test_flash_and_beep_stay_together(self):
        """Un lampo e un suono nello stesso istante, ogni secondo e un po'."""
        w, h, times = 32, 32, [0.4 + 1.13 * i for i in range(8)]
        beep = (np.sin(np.arange(2205) * 0.3) * 20000).astype('>i2').tobytes()
        # ripresa a 25 fotogrammi/s: ogni modifica si vede al fotogramma dopo
        seen = lambda t: np.ceil(t * 25) / 25
        rec = Recording(w, h, duration=10.0, frames=250)
        for t in times:
            rec.updates.append(Update(seen(t), [(y, 0, b'\xff' * w * 3) for y in range(h)]))
            rec.updates.append(Update(seen(t + 0.2), [(y, 0, bytes(w * 3)) for y in range(h)]))
            rec.audio.append(AudioBlock(t, 1, 22050, 0x10000, beep, 0, 0x8000, 0x100, 1))
        render(rec, self.out, fps=50)
        luma = np.frombuffer(ffmpeg('-i', self.out, '-vf', 'scale=1:1', '-pix_fmt', 'gray',
                                    '-f', 'rawvideo'), np.uint8) > 128
        pcm = np.frombuffer(ffmpeg('-i', self.out, '-ac', '1', '-ar', '48000', '-f', 's16le'),
                            '<i2')
        flashes = np.flatnonzero(luma[1:] & ~luma[:-1]) + 1
        self.assertEqual(len(flashes), len(times))
        errors = []
        for t, f in zip(times, flashes / 50):
            near = np.abs(pcm[int((t - 0.3) * 48000):int((t + 0.3) * 48000)]) > 3000
            sound = t - 0.3 + near.argmax() / 48000
            errors.append(f - sound)
        self.assertLess(max(map(abs, errors)), 0.04)
        self.assertLess(abs(np.mean(errors)), 0.015)

    def luma(self):
        """Luminosita' media di ogni fotogramma del video."""
        return np.frombuffer(ffmpeg('-i', self.out, '-vf', 'scale=1:1', '-pix_fmt', 'gray',
                                    '-f', 'rawvideo'), np.uint8)

    def test_interrupted_recording_keeps_its_times(self):
        # senza DONE si conoscono solo i fotogrammi con modifiche, qui tre in 30 s
        full, black = [(0, 0, b'\xff' * 48)], [(0, 0, bytes(48))]
        rec = Recording(16, 1, duration=30.0, frames=3, complete=False,
                        updates=[Update(0.0, black), Update(10.0, full), Update(20.0, black)])
        render(rec, self.out, scale=16)
        on = np.flatnonzero(self.luma() > 128) / 25
        self.assertAlmostEqual(on[0], 10, delta=0.06)
        self.assertAlmostEqual(on[-1], 20, delta=0.1)

    def test_black_recording(self):
        render(Recording(32, 32, duration=1.0, frames=20), self.out)
        self.assertLess(self.luma().max(), 20)

    def test_colours_are_marked_and_right(self):
        colours = (255, 0, 0), (0, 255, 0), (0, 0, 255), (200, 120, 40)
        for c in colours:
            rec = Recording(300, 200, duration=0.2, frames=4,
                            updates=[Update(0.0, [(y, 0, bytes(c) * 300) for y in range(200)])])
            render(rec, self.out)
            v = self.probe()['video']
            self.assertEqual({v.get(k) for k in ('color_space', 'color_primaries',
                                                 'color_transfer')}, {'bt709'})
            px = ffmpeg('-i', self.out, '-frames:v', '1', '-vf', 'scale=in_color_matrix=bt709,'
                        'format=rgb24,crop=1:1', '-f', 'rawvideo')
            for got, want in zip(px, c):
                self.assertAlmostEqual(got, want, delta=4)

    def test_damaged_row_stops_ffmpeg(self):
        rec = Recording(8, 8, duration=1.0, frames=20, updates=[Update(0.0, [(9, 0, bytes(24))])])
        with self.assertRaisesRegex(ValueError, 'danneggiata'):
            render(rec, self.out)

    def test_empty_ranges_are_refused(self):
        with self.assertRaises(ValueError):
            render(sample(), self.out, start=30)
        with self.assertRaises(ValueError):
            render(Recording(4, 4, duration=1.0), self.out)


if __name__ == '__main__':
    unittest.main()
