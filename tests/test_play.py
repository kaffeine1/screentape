# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Il lettore della finestra (mp4/play.c): in ogni momento, anche tornando indietro, mostra e fa
sentire quello che c'e' nella ripresa. Gira la versione per questo computer (`make check`)."""
import os
import subprocess
import unittest

import numpy as np

from screentape.parse import load
from tests.sample import CLOCK, SAMPLE, done, song, vide
from tests.test_mp4 import EXE, Base, noise, rows
from tests.test_parse import bts2, build

HEARD = 5000


def film(w, h, chunks):
    return bts2(chunks, width=w, height=h, eclock=CLOCK)


class Play(Base):
    def pictures(self, data, times, scale=1):
        rc, err, path, out = self.run_it(data, '-play', str(scale), after=times)
        self.assertEqual((rc, err), (0, ''))
        rec = load(path)
        w, h = rec.width, rec.height
        got = np.fromfile(out, np.uint8).reshape(len(times), h // scale, w // scale, 3)
        step = rec.duration / rec.frames if rec.frames else 0
        if not rec.complete:
            step = min(step, 0.05)
        images = [(t - step / 2, np.frombuffer(px, np.uint8).reshape(h, w, 3)) for t, px in rec.images()]
        for time, picture in zip(times, got):
            want = np.zeros((h, w, 3), np.uint8)
            for t, px in images:
                if t * 1000 <= time:
                    want = px
            if scale > 1:
                n = scale * scale
                hs, ws = h // scale, w // scale
                want = (want[:hs * scale, :ws * scale].reshape(hs, scale, ws, scale, 3).astype(int).sum((1, 3)) + n // 2) // n
            with self.subTest(time=time, scale=scale):
                np.testing.assert_array_equal(picture, want)

    def run_it(self, data, *options, after=(), **more):
        """Come in test_mp4, con i tempi dopo i nomi dei file."""
        path, out = os.path.join(self.dir, 'p.dat'), os.path.join(self.dir, 'p.out')
        if isinstance(data, bytes):
            with open(path, 'wb') as f:
                f.write(data)
        else:
            path = data
        r = subprocess.run([EXE, *options, path, out, *map(str, after)], capture_output=True, text=True, timeout=60)
        self.said = r.stdout
        return r.returncode, r.stderr, path, out

    def moving(self, rnd, w, h, n=40, seconds=8):
        """Una prima immagine intera, poi pezzi a caso."""
        t, chunks = 0.013, [vide(0.001, rows(noise(rnd, w, h)))]
        for _ in range(n):
            t += rnd.random() * 2 * seconds / n
            x, y = int(rnd.integers(0, w)), int(rnd.integers(0, h))
            px = rnd.integers(0, 256, (int(rnd.integers(1, h - y + 1)), int(rnd.integers(1, w - x + 1)), 3)).astype(np.uint8)
            chunks.append(vide(t, rows(px, x, y)))
        return t, chunks

    def test_any_time_in_any_order(self):
        rnd = np.random.default_rng(1)
        for w, h in (70, 50), (16, 16), (33, 1):
            end, chunks = self.moving(rnd, w, h)
            times = [0, 1, *map(int, rnd.integers(0, int(end * 1100), 25)), 0, int(end * 1000) + 50, 5]
            self.pictures(film(w, h, chunks + [done(end, 160)]), times)
            self.pictures(film(w, h, chunks), times[:8])         # interrotta: senza DONE

    def test_sound_between_the_pictures_is_skipped(self):
        rnd = np.random.default_rng(2)
        end, chunks = self.moving(rnd, 40, 30, 12)
        sound = [x for _, x in song(rnd, 0x100)]
        mixed = [c for pair in zip(chunks, sound + [chunks[-1]] * len(chunks)) for c in pair if c in chunks or c in sound]
        mixed = [c for i, c in enumerate(mixed) if c not in mixed[:i]]
        self.pictures(film(40, 30, mixed + [done(end, 100)]), [3000, 500, 9000, 0])

    def test_a_lot_of_sound_between_two_pictures(self):
        """Si cerca a pezzi l'immagine dopo: nessuna va persa, e quella di prima resta."""
        rnd = np.random.default_rng(6)
        end, chunks = self.moving(rnd, 40, 30, 4)
        quiet = [x for _, x in song(rnd, 0x100)] * 40
        self.pictures(film(40, 30, chunks[:3] + quiet + chunks[3:] + quiet + [done(end, 100)]),
                      [int(end * 1000), 0, 2000, int(end * 1000) + 9, 5000])

    def test_smaller(self):
        rnd = np.random.default_rng(3)
        end, chunks = self.moving(rnd, 75, 53)
        for scale in 2, 4, 8, 16:
            self.pictures(film(75, 53, chunks + [done(end, 160)]), [0, 2500, 900, 7000], scale)

    def test_first_version_of_the_format(self):
        data = build(5, 3, 1000, [(10, 1, 8000, 0x10000, b'\1\2' * 40, 0)],
                     [(0, {y: bytes([y * 9] * 15) for y in range(3)}), (500, {1: b'abc' * 5}), (900, {}), (1500, {0: b'xyz' * 5})])
        self.pictures(data, [0, 499, 700, 1600, 0, 1499])

    @unittest.skipUnless(os.path.exists(SAMPLE), 'manca tests/samples/natale.dat')
    def test_original_recording(self):
        self.pictures(SAMPLE, [0, 4000, 2000, 9000], 2)

    def test_scale(self):
        for (w, h), scale in (((640, 360), 1), ((641, 360), 2), ((640, 361), 2), ((1280, 720), 2), ((100, 1500), 8)):
            self.assertEqual(self.run_it(film(w, h, [done(1, 1)]), '-play', '1', after=[0])[0], 0)
            self.assertEqual(self.said, f'1000 ms, scale {scale}\n')

    def test_damaged(self):
        rnd = np.random.default_rng(4)
        end, chunks = self.moving(rnd, 40, 30, 5)
        data = film(40, 30, chunks + [done(end, 100)])
        for _ in range(60):
            bad = bytearray(data)
            for i in rnd.integers(0, len(bad), 3):
                bad[i] = int(rnd.integers(0, 256))
            rc, err, *_ = self.run_it(bytes(bad), '-play', '2', after=[100, 5000, 0])
            self.assertIn(rc, (0, 1))
            self.assertNotIn('Sanitizer', err)
            self.assertNotIn('runtime error', err)

    def test_sound_from_any_time(self):
        rnd = np.random.default_rng(5)
        for n in 1, 3:
            sound = sorted((x for k in range(n) for x in song(rnd, 0x100 * (k + 1))), key=lambda x: x[0])
            # Piano: insieme non superano mai il massimo, che qui viene tagliato e nel video ridotto.
            quiet = [(k, d[:12] + (int.from_bytes(d[12:16], 'big') // 4).to_bytes(4, 'big') + d[16:]) for _, (k, d) in sound]
            data = film(16, 16, [vide(0, rows(noise(rnd, 16, 16)))] + quiet + [done(14, 100)])
            times = [0, 7000, 3210, 13990, 1, 20000]
            rc, err, path, out = self.run_it(data, '-hear', after=times)
            self.assertEqual((rc, err), (0, ''))
            rate, channels = map(int, (self.said.split()[0], self.said.split()[2]))
            got = np.fromfile(out, '<i2').reshape(len(times), HEARD, channels).astype(int)
            rc, err, path, out = Base.run_it(self, data, '-pcm', str(rate), str(channels), name='all')
            self.assertEqual((rc, err), (0, ''))
            whole = np.fromfile(out, '<i2').reshape(-1, channels).astype(int)
            whole = np.concatenate([whole, np.zeros((HEARD * 2, channels), int)])
            for time, heard in zip(times, got):
                at = min(time * rate // 1000, len(whole) - HEARD * 2)
                with self.subTest(programs=n, time=time):
                    self.assertLessEqual(np.abs(heard - whole[at:at + HEARD]).max(), 2 * n)
            self.assertGreater(np.abs(got).max(), 100)

    def test_a_reading_that_fails(self):
        """Dopo un errore del disco si puo' chiedere di nuovo: niente letture fuori posto, stesso suono."""
        rnd = np.random.default_rng(7)
        sound = [x for _, x in sorted((x for k in range(2) for x in song(rnd, 0x100 * (k + 1))), key=lambda x: x[0])]
        data = film(16, 16, [vide(0, rows(noise(rnd, 16, 16)))] + sound + [done(14, 100)])
        times = [0, 3210, 7000]
        path, out = self.run_it(data, '-hear', after=times)[2:]
        with open(out, 'rb') as f:
            want = f.read()
        failed = 0
        for n in range(1, 40):
            r = subprocess.run([EXE, '-hear', path, out, *map(str, times)], capture_output=True, text=True, timeout=60,
                               env={**os.environ, 'FAIL_AT': str(n)})
            self.assertEqual((r.returncode, r.stderr), (0, ''), n)
            failed += r.stdout.count('failed')
            with open(out, 'rb') as f:
                self.assertEqual(f.read(), want, n)
        self.assertGreater(failed, 5)            # le letture sono poche: gli altri n non arrivano


if __name__ == '__main__':
    unittest.main()
