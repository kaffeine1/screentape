# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""L'app per il Mac (`make app`) deve dare gli stessi risultati degli strumenti in host/."""
import os
import platform
import shutil
import struct
import subprocess
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor

import numpy as np

from screentape.mix import mix
from screentape.parse import load
from tests.sample import SAMPLE
from tests.test_parse import bts2, build

APP = os.path.join(os.path.dirname(__file__), '..', 'build', 'mac', platform.machine())
CLOCK = 709379


def audi(t, data, request=0x100, link=0, freq=8000, typ=1, vol=0x10000, pos=0x8000):
    return b'AUDI', struct.pack('>8I', round(t * CLOCK), typ, freq, vol, pos, link, request, 1) + data


def vide(t, rows):
    """rows: (y, x, dati RGB), non compressi."""
    body = b''.join(struct.pack('>4H', y, x, len(px) // 3, 0) + px + bytes(-len(px) % 4) for y, x, px in rows)
    return b'VIDE', struct.pack('>2I', round(t * CLOCK), len(rows)) + body


def done(seconds, frames):
    return b'DONE', struct.pack('>6I', round(seconds * CLOCK), frames, 0, 0, 0, 0)


def song(rnd, base):
    """Un programma che suona blocchi legati, con imprevisti: pause, tagli, blocchi persi."""
    typ = int(rnd.choice([0, 1, 2, 3, 8, 10]))
    size = {0: 1, 1: 2, 2: 2, 3: 4, 8: 4, 10: 8}[typ]
    freq, speed = int(rnd.choice([8000, 11025, 22050, 44100])), rnd.uniform(0.99, 1.01)
    t, link, out, n = rnd.random(), 0, [], int(rnd.integers(500, 6000))
    for i in range(int(rnd.integers(5, 12 * freq // n + 6))):
        request = base + i % 2
        if rnd.random() > 0.03:
            out.append((t, audi(t, rnd.bytes(n * size), request, link, freq, typ,
                                int(rnd.integers(0, 0x10001)), int(rnd.integers(0, 0x10001)))))
        link = request
        t += n / (freq * speed) + rnd.random() * 0.004
        if rnd.random() < 0.05:
            t += rnd.uniform(-0.5, 1) * n / freq
    return out


class Base(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.dir = d.name

    def run_app(self, what, data, name='t'):
        """Il codice d'uscita, il messaggio e il file scritto."""
        path = data
        if isinstance(data, bytes):
            path = os.path.join(self.dir, name + '.dat')
            with open(path, 'wb') as f:
                f.write(data)
        out = os.path.join(self.dir, name + '.out')
        r = subprocess.run([APP, what, path, out], capture_output=True, text=True, timeout=60)
        return r.returncode, r.stderr, path, out


@unittest.skipUnless(os.path.exists(APP), 'serve make app')
class Same(Base):
    def compare(self, data, name='t'):
        rc, err, path, out = self.run_app('--pcm', data, name)
        self.assertEqual((rc, err), (0, ''))
        want, got = mix(load(path)), np.fromfile(out, '<i2').reshape(-1, 2)
        self.assertEqual(got.shape, want.shape)
        self.assertLessEqual(np.abs(got.astype(int) - want).max(initial=0), 1)
        rc, err, path, out = self.run_app('--rgb', path, name)
        self.assertEqual((rc, err), (0, ''))
        with open(out, 'rb') as f:
            self.assertEqual(f.read(), b''.join(rgb for _, rgb in load(path).images()))
        return want

    @unittest.skipUnless(os.path.exists(SAMPLE), 'manca tests/samples/natale.dat')
    def test_original_recording(self):
        self.compare(SAMPLE)

    def test_random_songs(self):
        def one(seed):
            rnd = np.random.default_rng(seed)
            blocks = sorted((x for k in range(int(rnd.integers(1, 4))) for x in song(rnd, 0x100 * (k + 1))),
                            key=lambda x: x[0])
            end = [] if seed % 3 == 0 else [done(rnd.uniform(3, 14), 20)]
            return self.compare(bts2([b for _, b in blocks] + end, eclock=CLOCK), f's{seed}')
        with ThreadPoolExecutor(4) as pool:
            loud = [np.abs(x.astype(int)).max() for x in pool.map(one, range(24))]
        self.assertGreater(min(loud), 100)

    def test_long_song_with_drift(self):
        rnd = np.random.default_rng(9)
        blocks = [audi(0.2 + (0.001 * i if i < 2 else (i - 1) * 0.1005 + rnd.random() * 0.01), rnd.bytes(1600),
                       0x100 + i % 2, 0x100 + (i + 1) % 2 if i else 0) for i in range(400)]
        self.compare(bts2(blocks + [done(41, 20)], eclock=CLOCK))

    def test_prototype_format(self):
        self.compare(build(3, 2, 100, [(10, 1, 8000, 0x10000, b'\x40\0' * 801, 0), (12, 1, 8000, 0x8000, b'\x20\0' * 99, 7)],
                           [(0, {0: bytes(range(9)), 1: b'abcdefghi'}), (50, {1: b'123456789'})]))

    def test_packed_rows(self):
        px = bytes([5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 1, 1, 1, 2, 2, 2, 3, 3, 3, 255, 9, 8, 7])   # 6 diversi, 129 uguali
        row = struct.pack('>2I4H', 0, 1, 1, 3, 6 + 129, len(px)) + px + bytes(-len(px) % 4)
        self.compare(bts2([(b'VIDE', row), done(1, 20)], width=140, eclock=CLOCK))

    def test_damaged_files_give_a_message(self):
        good = bts2([vide(0, [(0, 0, bytes(6))]), audi(0, bytes(1600)), done(1, 20)], eclock=CLOCK)
        for name, data in {
            'altro': b'ciao', 'vuoto': b'', 'versione': good[:7] + b'\3' + good[8:], 'larghezza': bts2([], width=0),
            'orologio': bts2([], eclock=0), 'giorni': bts2([(b'DONE', b'\xff' * 24)], eclock=1),
            'niente': bts2([done(1, 0)], eclock=CLOCK), 'corto': bts2([(b'AUDI', bytes(8))]),
            'fuori': bts2([vide(0, [(9, 0, bytes(6))]), done(1, 20)], eclock=CLOCK),
            'troncata': build(2, 2, 100, [(0, 1, 8000, 0x10000, b'\1\2', 0)], [])[:40],
        }.items():
            with self.subTest(name=name):
                rc, err, _, out = self.run_app('--video', data, name)
                self.assertEqual(rc, 1, err)
                self.assertRegex(err, '^screentape: .')
                self.assertFalse(os.path.exists(out))

    def test_random_damage_never_crashes(self):
        """Swift ferma il programma se un conto esce dai limiti: qui si vedrebbe un segnale."""
        rnd = np.random.default_rng(4)
        good = bts2([vide(0, [(0, 0, bytes(6)), (1, 1, bytes(3))]),
                     *(audi(0.1 * i, rnd.bytes(1600), 1 + i % 2, 2 - i % 2) for i in range(12)), done(2, 40)], eclock=CLOCK)
        old = build(2, 2, CLOCK, [(9, 1, 8000, 0x10000, bytes(1600), 0)] * 3, [(0, {0: bytes(6)}), (9, {1: bytes(6)})])

        def one(seed):
            rnd = np.random.default_rng(seed)
            data = bytearray(old if seed % 4 == 0 else good)
            for _ in range(int(rnd.integers(1, 4))):
                # soprattutto nelle intestazioni: li' stanno i numeri
                at = int(rnd.integers(4, 160)) if rnd.random() < 0.7 else int(rnd.integers(4, len(data)))
                data[at] = int(rnd.choice([0, 1, 127, 128, 255]))
            return seed, *self.run_app(('--pcm', '--rgb')[seed % 2], bytes(data), f'r{seed}')[:2]
        with ThreadPoolExecutor(4) as pool:
            for seed, rc, err in pool.map(one, range(200)):
                self.assertIn(rc, (0, 1), (seed, err))


@unittest.skipUnless(os.path.exists(APP) and shutil.which('ffmpeg'), 'servono make app e ffmpeg')
class Movie(Base):
    def test_video_beside_the_recording(self):
        """Nomi liberi, niente sovrascritto, niente lasciato a meta'."""
        def beside(name, stop=2):
            r = subprocess.run([APP, '--beside', os.path.join(self.dir, name), str(stop)], capture_output=True,
                               text=True, timeout=60, env={**os.environ, 'TMPDIR': tmp})
            return r.stdout.strip() if r.returncode == 0 else (r.returncode, r.stderr)
        data = bts2([vide(0, [(0, 0, bytes(6))]), done(1, 20)], eclock=CLOCK)
        for name in 'a.dat', 'gioco v1.2', 'B.DAT':
            with open(os.path.join(self.dir, name), 'wb') as f:
                f.write(data)
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual([beside(n) for n in ('a.dat', 'a.dat', 'a.dat', 'gioco v1.2', 'B.DAT')],
                             ['a.mp4', 'a 2.mp4', 'a 3.mp4', 'gioco v1.2.mp4', 'B.mp4'])
            before = sorted(os.listdir(self.dir))
            for stop in 0, 0.5, 1:              # anche dopo l'ultimo fotogramma
                self.assertEqual(beside('a.dat', stop)[0], 1)
            if os.getuid():
                os.chmod(self.dir, 0o555)
                try:
                    code, message = beside('a.dat')
                finally:
                    os.chmod(self.dir, 0o755)
                self.assertEqual(code, 1)
                self.assertIn(os.path.basename(self.dir), message)
            self.assertEqual(sorted(os.listdir(self.dir)), before)
            left = [f for _, _, files in os.walk(tmp) for f in files if 'mp4' in f]
            self.assertEqual(left, [])

    def ffmpeg(self, *args):
        return subprocess.run(['ffmpeg', '-v', 'error', *args, '-'], check=True, capture_output=True).stdout

    def video(self, chunks, **size):
        rc, err, _, out = self.run_app('--video', bts2(chunks, eclock=CLOCK, **size))
        self.assertEqual((rc, err), (0, ''))
        return out

    def size(self, out):
        r = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v', '-of', 'csv=p=0', '-show_entries',
                            'stream=width,height,color_space,nb_frames', out], check=True, capture_output=True, text=True)
        return r.stdout.strip()

    def test_colours_and_odd_size(self):
        colours = (255, 0, 0), (0, 255, 0), (0, 0, 255), (200, 120, 40), (255, 255, 255)
        rows = [(y, x * 161, bytes(c) * 161) for y in range(601) for x, c in enumerate(colours)]
        out = self.video([vide(0, rows), done(0.4, 8)], width=805, height=601)
        self.assertEqual(self.size(out), '806,602,bt709,10')
        px = np.frombuffer(self.ffmpeg('-i', out, '-frames:v', '1', '-vf', 'scale=in_color_matrix=bt709,format=rgb24',
                                       '-f', 'rawvideo'), np.uint8).reshape(602, 806, 3).astype(int)
        for x, c in enumerate(colours):
            self.assertLessEqual(np.abs(px[300, x * 161 + 80] - c).max(), 4, c)
        self.assertLessEqual(np.abs(px[-1, 80::161] - colours).max(), 4)
        self.assertLessEqual(np.abs(px[300, -1] - 255).max(), 4)

    def test_flash_and_beep_stay_together(self):
        times = [0.4 + 1.13 * i for i in range(8)]
        beep = (np.sin(np.arange(2205) * 0.3) * 20000).astype('>i2').tobytes()
        seen = lambda t: np.ceil(t * 25) / 25   # noqa: E731  ogni modifica si vede al fotogramma dopo
        chunks = []
        for t in times:
            chunks += [vide(seen(t), [(y, 0, b'\xff' * 96) for y in range(32)]), audi(t, beep, freq=22050),
                       vide(seen(t + 0.2), [(y, 0, bytes(96)) for y in range(32)])]
        out = self.video([*chunks, done(10, 250)], width=32, height=32)
        luma = np.frombuffer(self.ffmpeg('-i', out, '-vf', 'scale=1:1', '-pix_fmt', 'gray', '-f', 'rawvideo'), np.uint8) > 128
        pcm = np.frombuffer(self.ffmpeg('-i', out, '-ac', '1', '-ar', '48000', '-f', 's16le'), '<i2')
        flashes = np.flatnonzero(luma[1:] & ~luma[:-1]) + 1
        self.assertEqual((len(luma), len(flashes)), (250, len(times)))
        self.assertAlmostEqual(len(pcm) / 48000, 10, delta=0.05)
        errors = []
        for t, f in zip(times, flashes / 25):
            near = np.abs(pcm[int((t - 0.3) * 48000):int((t + 0.3) * 48000)]) > 3000
            errors.append(f - (t - 0.3 + near.argmax() / 48000))
        self.assertLess(max(map(abs, errors)), 0.05)
        self.assertLess(abs(np.mean(errors)), 0.02)

    def test_black_and_silent(self):
        out = self.video([done(1, 20)], width=32, height=32)
        self.assertEqual(self.size(out), '1056,1056,bt709,25')
        self.assertLess(max(self.ffmpeg('-i', out, '-vf', 'scale=1:1', '-pix_fmt', 'gray', '-f', 'rawvideo')), 20)


if __name__ == '__main__':
    unittest.main()
