"""Prova completa: dalla ripresa originale all'MP4."""
import os
import shutil
import tempfile
import unittest
import wave

from btsrec.parse import load
from btsrec.render import render

SAMPLE = os.path.join(os.path.dirname(__file__), 'samples', 'natale.dat')


@unittest.skipUnless(shutil.which('ffmpeg'), 'ffmpeg non installato')
class Render(unittest.TestCase):
    def test_sample_to_mp4(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'natale.mp4')
            dur, peak = render(load(SAMPLE), out)
            self.assertAlmostEqual(dur, 116726 / 2 / 22050)
            self.assertEqual(peak, 26940)
            with open(out, 'rb') as f:
                self.assertEqual(f.read(8)[4:], b'ftyp')
            with wave.open(out + '.wav') as w:
                self.assertEqual((w.getnchannels(), w.getsampwidth(), w.getframerate()),
                                 (1, 2, 22050))


if __name__ == '__main__':
    unittest.main()
