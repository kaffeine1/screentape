# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Linea temporale e missaggio dell'audio."""
import unittest
from unittest import mock

import numpy as np

from screentape.mix import RATE, mix, samples, segments
from screentape.parse import AudioBlock, Recording


def block(t, data, request=0, link=0, freq=8000, typ=1, vol=0x10000, pos=0x8000):
    return AudioBlock(t, typ, freq, vol, data, link, pos, request, 1)


def tone(n, value=0x4000):
    return np.full(n, value, '>i2').tobytes()


def player(start, seconds, speed=1.0, n=800, freq=8000, base=0x100, jitter=0.0, seed=1):
    """Un programma con due richieste alternate, su un hardware a `speed` volte freq."""
    rnd = np.random.default_rng(seed)
    out, dur = [], n / (freq * speed)
    for i in range(int(seconds / dur)):
        # il blocco i si invia quando finisce i-2, con un po' di ritardo
        t = start + (0.001 * i if i < 2 else (i - 1) * dur + rnd.random() * jitter)
        out.append(block(t, tone(n), base + i % 2, base + (i + 1) % 2 if i else 0, freq))
    return out


class Samples(unittest.TestCase):
    def test_every_type_reaches_the_same_level(self):
        for typ, raw in {0: b'\x40', 1: b'\x40\0', 8: b'\x40\0\0\0', 2: b'\x40\x40',
                         3: b'\x40\0\x40\0', 10: b'\x40\0\0\0' * 2}.items():
            x = samples(block(0, raw * 5, typ=typ))
            self.assertEqual(x.shape, (5, 2))
            np.testing.assert_allclose(x, 0.5)

    def test_stereo_sides_volume_and_position(self):
        x = samples(block(0, b'\x40\0\xc0\0', typ=3, vol=0x8000))
        np.testing.assert_allclose(x, [[0.25, -0.25]])
        np.testing.assert_allclose(samples(block(0, b'\x20\0', pos=0)), [[0.5, 0]])
        np.testing.assert_allclose(samples(block(0, b'\x20\0', pos=0x10000)), [[0, 0.5]])

    def test_unknown_type_and_cut_sample(self):
        self.assertIsNone(samples(block(0, b'abcd', typ=99)))
        self.assertEqual(len(samples(block(0, b'\x40\0\x40'))), 1)


class Timeline(unittest.TestCase):
    def test_linked_blocks_play_one_after_the_other(self):
        segs = segments([block(1.0, tone(800), 1), block(1.01, tone(800), 2, 1),
                         block(1.12, tone(800), 1, 2)])
        self.assertEqual(len(segs), 1)
        self.assertEqual((segs[0].start, segs[0].length), (1.0, 2400))

    def test_pause_between_two_sentences_is_kept(self):
        # il secondo ha ancora il link della frase prima, finita da un pezzo
        segs = segments([block(1.0, tone(800), 1), block(3.0, tone(800), 2, 1)])
        self.assertEqual([s.start for s in segs], [1.0, 3.0])

    def test_two_programs_are_separate_sounds(self):
        a, b = player(0.5, 2), player(0.7, 2, base=0x200)
        segs = segments(sorted(a + b))
        self.assertEqual(sorted(s.start for s in segs), [0.5, 0.7])

    def test_link_to_another_frequency_waits_for_the_end(self):
        segs = segments([block(1.0, tone(8000), 1), block(1.1, tone(800), 2, 1, freq=4000)])
        self.assertEqual([(s.start, s.freq) for s in segs], [(1.0, 8000), (2.0, 4000)])

    def test_aborted_sound_is_cut(self):
        segs = segments([block(1.0, tone(8000), 1), block(1.3, tone(800), 1)])
        self.assertAlmostEqual(segs[0].end, 1.3, places=3)
        self.assertEqual(segs[1].start, 1.3)

    def test_ten_minutes_on_a_clock_that_is_not_exact(self):
        for speed in 0.995, 1.0, 1.005:
            seg, = segments(player(2.0, 600, speed, jitter=0.02))
            self.assertAlmostEqual(seg.end, 602.0, delta=0.12)      # un blocco dura 0.1
            self.assertAlmostEqual(seg.speed, speed, places=4)

    def test_recording_that_starts_in_the_middle_of_a_song(self):
        # il primo blocco visto aspetta la fine di uno inviato prima della ripresa
        for n in 800, 8000:
            dur = n / 8000
            song = [b for b in player(0, 60, n=n, jitter=0.005) if b.time > 10.5]
            seg, = segments(song)
            self.assertAlmostEqual(seg.start, np.floor(song[0].time / dur) * dur + dur, delta=0.006)
            self.assertAlmostEqual(seg.end, 60, delta=0.02)

    def test_lost_blocks_leave_a_hole(self):
        for n in 800, 8000:
            for lost in 1, 2, 3:
                with self.subTest(n=n, lost=lost):
                    song = player(0, 60, n=n)
                    del song[20:20 + lost]
                    segs = segments(song)
                    self.assertEqual(len(segs), 2)
                    self.assertAlmostEqual(segs[0].end, 20 * n / 8000, delta=0.005)
                    self.assertAlmostEqual(segs[1].start, (20 + lost) * n / 8000, delta=0.005)
                    self.assertAlmostEqual(segs[1].end, 60, delta=0.005)

    def test_pause_is_not_clock_drift(self):
        first = [block(0.001 * i, tone(32000), 1 + i, i) for i in range(4)]
        for pause in 0.1, 0.2:
            segs = segments(first + [block(16 + pause, tone(8000), 4)])
            self.assertEqual([(s.start, s.end) for s in segs], [(0, 16), (16 + pause, 17 + pause)])

    def test_old_link_after_a_long_pause(self):
        segs = segments([block(1.0, tone(800), 1), block(1.001, tone(800), 2, 1),
                         block(30.0, tone(800), 1, 2), block(30.001, tone(800), 2, 1)])
        self.assertEqual([(s.start, s.length) for s in segs], [(1.0, 1600), (30.0, 1600)])

    def test_bts1_without_request_addresses(self):
        segs = segments([block(0.2, tone(800)), block(0.21, tone(800), 0, 0x99)])
        self.assertEqual([(s.start, s.length) for s in segs], [(0.2, 1600)])


class Mix(unittest.TestCase):
    def test_sound_is_where_it_should_be(self):
        rec = Recording(1, 1, audio=[block(0.5, tone(4000))], duration=2.0)
        x = mix(rec)
        self.assertEqual(x.shape, (2 * RATE, 2))
        loud = np.flatnonzero(x[:, 0])
        self.assertAlmostEqual(loud[0] / RATE, 0.5, places=3)
        self.assertAlmostEqual(loud[-1] / RATE, 1.0, places=3)
        y = mix(rec, 0.75, 1.5)
        np.testing.assert_array_equal(y, x[int(0.75 * RATE):int(1.5 * RATE)])

    def test_slices_do_not_change_the_sound(self):
        rnd = np.random.default_rng(3)
        song = [b._replace(data=rnd.integers(-9001, 9001, 700).astype('>i2').tobytes())
                for b in player(0.3, 4, n=700, freq=11025)]
        rec = Recording(1, 1, audio=sorted(song + player(1.1, 2, base=0x200)), duration=5.0)
        whole = mix(rec)
        self.assertGreater(np.abs(whole).max(), 9000)
        with mock.patch('screentape.mix.SLICE', 997):
            np.testing.assert_array_equal(mix(rec), whole)

    def test_two_loud_sounds_do_not_wrap_around(self):
        rec = Recording(1, 1, audio=[block(0, tone(800, 0x7fff), 1), block(0, tone(800, 0x7fff), 2)],
                        duration=0.1)
        x = mix(rec)
        self.assertEqual(x.max(), 32767)
        self.assertGreaterEqual(x.min(), 0)


if __name__ == '__main__':
    unittest.main()
