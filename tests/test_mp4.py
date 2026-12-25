# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""screentape-mp4, che sull'Amiga fa il video: stessi risultati degli strumenti in host/.

Quasi tutto gira con la versione per questo computer (`make check` la compila, con i controlli sugli
accessi alla memoria); se c'e' vamos, anche il programma per l'Amiga, che deve scrivere gli stessi byte.
"""
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor

import numpy as np

from screentape.mix import mix
from screentape.parse import load
from tests.sample import CLOCK, SAMPLE, audi, done, song, vide
from tests.test_parse import bts2, build

BUILD = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build')
EXE = os.path.join(BUILD, 'host', 'screentape-mp4')
VAMOS = os.environ.get('VAMOS') or shutil.which('vamos')


def noise(rnd, w, h, block=8):
    """Una figura a quadretti di colori a caso: righe per vide()."""
    px = np.kron(rnd.integers(0, 256, (h // block + 1, w // block + 1, 3)), np.ones((block, block, 1)))
    return px[:h, :w].astype(np.uint8)


def rows(px, x=0, y=0):
    return [(y + i, x, r.tobytes()) for i, r in enumerate(px)]


@unittest.skipUnless(os.path.exists(EXE), 'serve make check')
class Base(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.dir = d.name

    def run_it(self, data, *options, name='t', **env):
        """Il codice d'uscita, il messaggio e il file scritto."""
        path = data
        if isinstance(data, bytes):
            path = os.path.join(self.dir, name + '.dat')
            with open(path, 'wb') as f:
                f.write(data)
        out = os.path.join(self.dir, name + '.out')
        r = subprocess.run([EXE, *options, path, out], capture_output=True, text=True, timeout=60,
                           env={**os.environ, **env})
        return r.returncode, r.stderr, path, out


class Sound(Base):
    def compare(self, data, name='t', channels=2, rate=48000):
        rc, err, path, out = self.run_it(data, '-pcm', str(rate), str(channels), name=name)
        self.assertEqual((rc, err), (0, ''))
        want, got = mix(load(path), rate=rate), np.fromfile(out, '<i2').reshape(-1, channels)
        self.assertLessEqual(abs(len(got) - len(want)), 1)      # mezzo campione: arrotondato in su o al pari
        n = min(len(got), len(want))
        self.assertLessEqual(np.abs(got[:n].astype(int) - want[:n, :channels]).max(initial=0), 3)     # 1 per ogni suono insieme
        return want

    @unittest.skipUnless(os.path.exists(SAMPLE), 'manca tests/samples/natale.dat')
    def test_original_recording(self):
        self.assertGreater(np.abs(self.compare(SAMPLE).astype(int)).max(), 1000)

    def test_random_songs(self):
        def one(seed):
            rnd = np.random.default_rng(seed)
            blocks = sorted((x for k in range(int(rnd.integers(1, 4))) for x in song(rnd, 0x100 * (k + 1))),
                            key=lambda x: x[0])
            end = [] if seed % 3 == 0 else [done(rnd.uniform(3, 14), 20)]
            return self.compare(bts2([b for _, b in blocks] + end, eclock=CLOCK), f's{seed}',
                                rate=(48000, 44100, 22050)[seed % 3])
        with ThreadPoolExecutor(4) as pool:
            loud = [np.abs(x.astype(int)).max() for x in pool.map(one, range(40))]
        self.assertGreater(min(loud), 100)

    def test_long_song_with_drift(self):
        rnd = np.random.default_rng(9)
        blocks = [audi(0.2 + (0.001 * i if i < 2 else (i - 1) * 0.1005 + rnd.random() * 0.01), rnd.bytes(1600),
                       0x100 + i % 2, 0x100 + (i + 1) % 2 if i else 0) for i in range(400)]
        self.compare(bts2(blocks + [done(41, 20)], eclock=CLOCK))

    def test_many_sounds_at_once(self):
        """Piu' forte di quanto ci stia: tutto ridotto allo stesso modo."""
        tone = (np.sin(np.arange(16000) * 0.05) * 30000).astype('>i2').tobytes()
        want = self.compare(bts2([audi(0.01 * i, tone, 0x100 * (i + 1), 0, 8000) for i in range(30)] + [done(3, 60)],
                                 eclock=CLOCK))
        self.assertGreater(np.abs(want.astype(int)).max(), 32760)

    def test_prototype_format(self):
        self.compare(build(3, 2, 100, [(10, 1, 8000, 0x10000, b'\x40\0' * 801, 0), (12, 1, 8000, 0x8000, b'\x20\0' * 99, 7)],
                           [(0, {0: bytes(range(9))})]), channels=1)


@unittest.skipUnless(shutil.which('ffmpeg'), 'serve ffmpeg')
class Movie(Base):
    def ffmpeg(self, *args):
        r = subprocess.run(['ffmpeg', '-v', 'error', *args, '-'], check=True, capture_output=True)
        self.assertEqual(r.stderr.decode(), '')         # nemmeno un avviso dal decodificatore
        return r.stdout

    def video(self, data, name='t', **size):
        if isinstance(data, list):
            data = bts2(data, eclock=CLOCK, **size)
        rc, err, _, out = self.run_it(data, name=name)
        self.assertEqual((rc, err), (0, ''))
        return out

    def probe(self, out, entries, stream='v'):
        r = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', stream, '-of', 'csv=p=0', '-show_entries',
                            entries, out], check=True, capture_output=True, text=True)
        return [line.rstrip(',') for line in r.stdout.split()]

    def pictures(self, out, w, h):
        px = self.ffmpeg('-i', out, '-fps_mode', 'passthrough', '-enc_time_base', '-1', '-vf', 'scale=in_color_matrix=bt709:flags=neighbor,format=rgb24',
                         '-f', 'rawvideo')
        return np.frombuffer(px, np.uint8).reshape(-1, h, w, 3).astype(int)

    def times(self, out):
        return [float(t) for t in self.probe(out, 'packet=pts_time')]

    def test_pictures_and_times(self):
        """Ogni modifica diventa un'immagine, un po' prima di quando e' stata presa."""
        rnd = np.random.default_rng(3)
        w, h = 100, 70
        screen, want, chunks = np.zeros((h, w, 3), np.uint8), [], []
        for i in range(60):
            x, y = int(rnd.integers(0, w - 8)), int(rnd.integers(0, h - 8))
            part = noise(rnd, int(rnd.integers(1, w - x + 1)), int(rnd.integers(1, h - y + 1)))
            screen[y:y + part.shape[0], x:x + part.shape[1]] = part
            chunks.append(vide(0.02 + i * 0.6, rows(part, x, y)))
            want.append(screen.copy())
        out = self.video([*chunks, done(37, 740)], width=w, height=h)
        got = self.pictures(out, w, h)
        self.assertEqual(len(got), 60)
        for a, b in zip(got, want):                     # nei quadretti la luce conta, il colore sfuma ai bordi
            light = np.array([0.2126, 0.7152, 0.0722])
            self.assertLess(np.abs((a - b) @ light).mean(), 6)
        times = self.times(out)
        self.assertEqual(times[0], 0)
        np.testing.assert_allclose(times[1:], [0.02 + i * 0.6 - 0.025 for i in range(1, 60)], atol=0.001)
        self.assertAlmostEqual(float(self.probe(out, 'stream=duration')[0]), 37, delta=0.001)
        keys = [t for t, k in zip(times, self.probe(out, 'packet=flags')) if 'K' in k]
        self.assertEqual(len(keys), 2)                  # si puo' saltare a un punto ogni mezzo minuto

    def test_what_does_not_change_stays_the_same(self):
        """I quadrati fermi si saltano senza guardarli: restano uguali anche dopo tante immagini."""
        rnd = np.random.default_rng(5)
        full = noise(rnd, 96, 96)
        chunks = [vide(0, rows(full))] + [vide(0.05 * i, rows(noise(rnd, 16, 16), 40, 40)) for i in range(1, 100)]
        got = self.pictures(self.video([*chunks, done(5, 100)], width=96, height=96), 96, 96)
        self.assertEqual(len(got), 100)
        still = np.ones((96, 96), bool)
        still[32:64, 32:64] = False
        self.assertEqual(np.abs(got[1:] - got[0])[:, still].max(), 0)

    def test_colours_and_odd_size(self):
        colours = (255, 0, 0), (0, 255, 0), (0, 0, 255), (200, 120, 40), (255, 255, 255)
        for w, h in (805, 601), (81, 1), (16, 17):
            with self.subTest(w=w, h=h):
                line = b''.join(bytes(c) * (w // 5) for c in colours) + bytes(colours[-1]) * (w % 5)
                out = self.video([vide(0, [(y, 0, line) for y in range(h)]), done(0.4, 8)], width=w, height=h)
                self.assertEqual(self.probe(out, 'stream=width,height,color_space'), [f'{w + w % 2},{h + h % 2},bt709'])
                px = self.pictures(out, w + w % 2, h + h % 2)[0]
                if w > 80:
                    for x, c in enumerate(colours):
                        self.assertLessEqual(np.abs(px[h // 2, x * (w // 5) + w // 10] - c).max(), 6, c)
                self.assertLessEqual(np.abs(px[:, -1] - 255).max(), 6)
                self.assertLessEqual(np.abs(px[-1] - px[0]).max(), 6)

    def test_black_before_the_first_picture(self):
        out = self.video([vide(1, [(y, 0, b'\xff' * 96) for y in range(32)]), done(2, 40)], width=32, height=32)
        px = self.pictures(out, 32, 32)
        self.assertLess(px[0].max(), 3)
        self.assertGreater(px[1].min(), 250)
        self.assertEqual(len(px), 2)
        self.assertEqual(self.times(out), [0, 0.975])

    def test_flash_and_beep_stay_together(self):
        times = [0.4 + 1.13 * i for i in range(8)]
        beep = (np.sin(np.arange(2205) * 0.3) * 20000).astype('>i2').tobytes()
        seen = lambda t: np.ceil(t * 25) / 25   # noqa: E731  ogni modifica si vede al fotogramma dopo
        chunks = [vide(0, [(0, 0, bytes(3))])]
        for t in times:
            chunks += [vide(seen(t), [(y, 0, b'\xff' * 96) for y in range(32)]), audi(t, beep, freq=22050),
                       vide(seen(t + 0.2), [(y, 0, bytes(96)) for y in range(32)])]
        out = self.video([*chunks, done(10, 250)], width=32, height=32)
        self.assertEqual(self.probe(out, 'stream=sample_rate,channels', 'a'), ['44100,1'])
        light = self.pictures(out, 32, 32).mean((1, 2, 3)) > 128
        flashes = np.array(self.times(out))[light]
        pcm = np.frombuffer(self.ffmpeg('-i', out, '-ac', '1', '-ar', '48000', '-f', 's16le'), '<i2')
        self.assertEqual(len(flashes), len(times))
        self.assertAlmostEqual(len(pcm) / 48000, 10, delta=0.05)
        errors = []
        for t, f in zip(times, flashes):
            near = np.abs(pcm[int((t - 0.3) * 48000):int((t + 0.3) * 48000)]) > 3000
            errors.append(f - (t - 0.3 + near.argmax() / 48000))
        self.assertLess(max(map(abs, errors)), 0.025)
        self.assertLess(abs(np.mean(errors)), 0.01)

    def test_sound_goes_on_without_pictures(self):
        """Suono fino alla fine, in tutti e due i canali e nel lato giusto."""
        tone = (np.sin(np.arange(4000) * 0.2) * 20000).astype('>i2').tobytes()
        out = self.video([vide(0, [(0, 0, bytes(6))])] + [audi(0.5 * i, tone, 0x100 + i % 2, 0x100 + (i + 1) % 2 if i else 0,
                                                              8000, 1, 0x10000, 0) for i in range(60)] + [done(30, 600)])
        self.assertEqual(self.probe(out, 'stream=sample_rate,channels', 'a'), ['22050,2'])
        pcm = np.frombuffer(self.ffmpeg('-i', out, '-f', 's16le'), '<i2').reshape(-1, 2).astype(float)
        self.assertAlmostEqual(len(pcm) / 22050, 30, delta=0.05)
        power = np.sqrt((pcm[22050:29 * 22050].reshape(-1, 22050, 2) ** 2).mean(1))
        self.assertGreater(power[:, 0].min(), 10000)
        self.assertLess(power[:, 1].max(), 50)

    def test_always_black(self):
        """Niente e' cambiato dal nero: la ripresa e' buona, con il suo audio."""
        tone = (np.sin(np.arange(8000) * 0.1) * 20000).astype('>i2').tobytes()
        out = self.video([audi(0, tone, freq=8000), done(1, 20)], width=32, height=32)
        self.assertEqual(self.probe(out, 'stream=codec_name,nb_frames,duration')[0], 'h264,1.000000,1')
        self.assertLess(np.frombuffer(self.ffmpeg('-i', out, '-f', 'rawvideo', '-pix_fmt', 'rgb24'), 'u1').max(), 3)
        self.assertGreater(np.abs(np.frombuffer(self.ffmpeg('-i', out, '-f', 's16le'), '<i2').astype(int)).max(), 15000)

    def test_silence_between_sounds(self):
        """Il silenzio non si comprime ogni volta: i suoni dopo devono restare al loro posto e puliti."""
        tone = (np.sin(np.arange(4410) * 0.1) * 20000).astype('>i2').tobytes()
        starts = 0.5, 3, 3.3, 9, 9.05, 14
        out = self.video([vide(0, [(0, 0, bytes(6))])] + [audi(t, tone, 0x100 + 8 * i, freq=22050)
                                                              for i, t in enumerate(starts)] + [done(15, 300)])
        pcm = np.frombuffer(self.ffmpeg('-i', out, '-f', 's16le'), '<i2').astype(int)
        want = mix(load(os.path.join(self.dir, 't.dat')), rate=44100)[:, 0].astype(int)
        n = min(len(pcm), len(want))
        self.assertLess(np.sqrt(np.mean((pcm[:n] - want[:n]) ** 2.0)), 150)
        quiet = np.convolve(np.abs(want[:n]), np.ones(8192), 'same') == 0
        self.assertGreater(quiet.sum(), 8 * 44100)
        self.assertEqual(np.abs(pcm[:n][quiet]).max(), 0)

    def test_file_has_nothing_strange(self):
        """Le parti del file una dopo l'altra, e ogni pezzo dove le tabelle dicono."""
        tone = bytes(range(256)) * 40
        out = self.video([vide(0.3 * i, [(0, 0, bytes([i, 9, 9] * 2))]) for i in range(30)]
                         + [audi(1, tone, freq=22050), done(9, 180)])
        with open(out, 'rb') as f:
            data = f.read()
        pos, kinds = 0, []
        while pos < len(data):
            size, kind = struct.unpack('>I4s', data[pos:pos + 8])
            kinds.append(kind)
            pos += size
        self.assertEqual((pos, kinds), (len(data), [b'ftyp', b'mdat', b'moov']))
        mdat = struct.unpack('>I', data[24:28])[0] - 8
        size = sum(int(n) for s in 'va' for n in self.probe(out, 'packet=size', s))
        self.assertEqual(size, mdat)

    def test_original_recording(self):
        if not os.path.exists(SAMPLE):
            self.skipTest('manca tests/samples/natale.dat')
        out = self.video(SAMPLE)
        self.assertEqual(self.probe(out, 'stream=width,height,nb_frames'), ['394,296,43'])


class Trouble(Base):
    GOOD = [vide(0, [(0, 0, bytes(range(6)))]), audi(0, bytes(1600)), vide(0.5, [(1, 0, b'\xff' * 6)]), done(1, 20)]

    def test_damaged_files_give_a_message(self):
        good = bts2(self.GOOD, eclock=CLOCK)
        for name, data in {
            'altro': b'ciao', 'vuoto': b'', 'versione': good[:7] + b'\3' + good[8:], 'larghezza': bts2([], width=0),
            'enorme': bts2([vide(0, []), done(1, 1)], width=20000, height=20000),
            'lunga': bts2([vide(0, []), done(1, 1)], width=8704, height=16),
            'orologio': bts2([], eclock=0), 'giorni': bts2([vide(0, []), (b'DONE', b'\xff' * 24)], eclock=1),
            'niente': bts2([done(1, 0)], eclock=CLOCK), 'corto': bts2([(b'AUDI', bytes(8))]),
            'fuori': bts2([vide(0, [(9, 0, bytes(6))]), done(1, 20)], eclock=CLOCK),
            'troncata': build(2, 2, 100, [(0, 1, 8000, 0x10000, b'\1\2', 0)], [])[:40],
        }.items():
            with self.subTest(name=name):
                rc, err, _, out = self.run_it(data, name=name)
                self.assertEqual(rc, 1, err)
                self.assertRegex(err, '^screentape-mp4: .')
                self.assertFalse(os.path.exists(out))

    def test_cut_off_recording_can_be_used(self):
        good = bts2(self.GOOD, eclock=CLOCK)
        for n in range(len(good) - 40, len(good)):
            rc, err, path, _ = self.run_it(good[:n], name=f'c{n}')
            self.assertEqual((rc, err), (0, ''), n)

    def test_random_damage_never_crashes(self):
        rnd = np.random.default_rng(4)
        good = bts2([vide(0, [(0, 0, bytes(6)), (1, 1, bytes(3))]),
                     *(audi(0.1 * i, rnd.bytes(1600), 1 + i % 2, 2 - i % 2) for i in range(12)),
                     vide(1, [(0, 0, bytes(6))]), done(2, 40)], eclock=CLOCK)
        old = build(2, 2, CLOCK, [(9, 1, 8000, 0x10000, bytes(1600), 0)] * 3, [(0, {0: bytes(6)}), (9, {1: bytes(6)})])

        def one(seed):
            rnd = np.random.default_rng(seed)
            data = bytearray(old if seed % 4 == 0 else good)
            for _ in range(int(rnd.integers(1, 4))):
                # soprattutto nelle intestazioni: li' stanno i numeri
                at = int(rnd.integers(4, 160)) if rnd.random() < 0.7 else int(rnd.integers(4, len(data)))
                data[at] = int(rnd.choice([0, 1, 127, 128, 255]))
            rc, err, _, out = self.run_it(bytes(data), name=f'r{seed}')
            left = os.path.exists(out)
            if left:
                os.remove(out)
            return seed, rc, err, left
        with ThreadPoolExecutor(6) as pool:
            for seed, rc, err, left in pool.map(one, range(300)):
                self.assertIn(rc, (0, 1), (seed, err))
                self.assertNotIn('Sanitizer', err, seed)
                self.assertEqual(left, rc == 0, seed)

    def test_stopped_anywhere_leaves_nothing(self):
        data = bts2([vide(0.1 * i, rows(noise(np.random.default_rng(i), 32, 32))) for i in range(9)]
                    + [audi(0.1 * i, bytes(1600), 1 + i % 2, 2 - i % 2 if i else 0) for i in range(9)] + [done(1, 20)],
                    width=32, height=32, eclock=CLOCK)
        n = 0
        while True:
            rc, err, _, out = self.run_it(data, STOP_AFTER=str(n))
            if rc == 0:
                break
            self.assertEqual((rc, err, os.path.exists(out)),
                             (1, 'screentape-mp4: stopped, no video has been made\n', False), n)
            n += 1
        self.assertGreater(n, 40)

    def test_recording_is_never_overwritten(self):
        path = os.path.join(self.dir, 'a.dat')
        data = bts2(self.GOOD, eclock=CLOCK)
        with open(path, 'wb') as f:
            f.write(data)
        r = subprocess.run([EXE, path, os.path.join(self.dir, '.', 'a.dat')], capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stderr),
                         (1, 'screentape-mp4: the video needs another name than the recording\n'))
        with open(path, 'rb') as f:
            self.assertEqual(f.read(), data)

    def test_progress_only_grows(self):
        data = bts2([vide(0.1 * i, rows(noise(np.random.default_rng(i), 320, 240))) for i in range(30)]
                    + [audi(0, bytes(88200 * 2), freq=22050), done(4, 80)], width=320, height=240, eclock=CLOCK)
        path = os.path.join(self.dir, 'p.dat')
        with open(path, 'wb') as f:
            f.write(data)
        r = subprocess.run([EXE, path, path + '.mp4'], capture_output=True, text=True, check=True,
                           env={**os.environ, 'SHOW_PROGRESS': '1'})
        percent = [int(line.split()[0]) for line in r.stdout.splitlines()[:-1]]
        self.assertEqual((percent[0], percent[-1]), (0, 100))
        self.assertEqual(percent, sorted(percent))
        self.assertGreater(len(set(percent)), 5)


@unittest.skipUnless(VAMOS and os.path.exists(os.path.join(BUILD, 'screentape-mp4')), 'serve vamos (o VAMOS=percorso)')
class OnTheAmiga(Base):
    """Il compilatore per l'Amiga puo' sbagliare: ne abbiamo visto uno (docs/architettura.md)."""
    def compare(self, data, name):
        rc, err, path, out = self.run_it(data, name=name)
        self.assertEqual((rc, err), (0, ''))
        shutil.copy(path, os.path.join(self.dir, name + '.dat')) if isinstance(data, str) else None
        r = subprocess.run([VAMOS, '-C', '68020', '-m', '8192', '-s', '16', '-V', f'work:{self.dir}',
                            '-V', f'prog:{BUILD}', 'prog:screentape-mp4', f'work:{name}.dat'],
                           capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        with open(out, 'rb') as a, open(os.path.join(self.dir, name + '.mp4'), 'rb') as b:
            self.assertTrue(a.read() == b.read(), name)

    @unittest.skipUnless(os.path.exists(SAMPLE), 'manca tests/samples/natale.dat')
    def test_original_recording(self):
        self.compare(SAMPLE, 'natale')

    def test_random_recordings(self):
        def one(seed):
            rnd = np.random.default_rng(seed)
            w, h = int(rnd.integers(1, 90)), int(rnd.integers(1, 60))
            blocks = sorted((x for k in range(int(rnd.integers(1, 4))) for x in song(rnd, 0x100 * (k + 1))),
                            key=lambda x: x[0])
            blocks = [b for t, b in blocks if t < 4]
            chunks = [vide(0.3 * i * rnd.random() + 0.3 * i, rows(noise(rnd, w, h))) for i in range(8)]
            end = [] if seed % 3 == 0 else [done(4, 80)]
            self.compare(bts2(chunks + blocks + end, width=w, height=h, eclock=CLOCK), f'a{seed}')
        with ThreadPoolExecutor(4) as pool:
            list(pool.map(one, range(8)))


if __name__ == '__main__':
    unittest.main()
