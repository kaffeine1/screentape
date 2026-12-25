# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""L'archivio si riapre con un altro programma, e il .readme segue le regole di Aminet."""
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
DIST = os.path.join(HERE, '..', 'dist')


class Archive(unittest.TestCase):
    @unittest.skipUnless(shutil.which('lha'), 'manca lha')
    def test_other_program_reads_it(self):
        r = random.Random(1)
        deep = b''.join(bytes([i]) * int(1.7 ** i) for i in range(20))     # codici oltre 16 bit
        with open(__file__, 'rb') as f:
            text = f.read()
        cases = {
            'empty': b'', 'one': b'a', 'two': b'ab', 'same': b'a' * 100000, 'pair': b'ab' * 40000,
            'noise': r.randbytes(70000), 'few': bytes(r.choices(b'xyz', k=50000)),
            'far': (x := r.randbytes(8192)) + x + b'!' + x, 'deep': bytes(r.sample(deep, len(deep))),
            'text': text * 3,
            'zeros': b''.join(bytes([0, n, n + 2, n + 21, 255 - n]) for n in range(100)) * 5,
            'block': bytes(r.choices(range(256), k=16384)), 'français'[:4]: b'dir' * 9}
        for n in range(17, 23):         # file di 17-22 simboli mai usati nella tabella
            cases['gap%d' % n] = bytes(r.choices([65, 66 + n, 67 + n, 200], k=3000))
        with tempfile.TemporaryDirectory() as d:
            root, out = os.path.join(d, 'in'), os.path.join(d, 'out')
            os.makedirs(os.path.join(root, 'drawer'))
            os.mkdir(out)
            for name, data in cases.items():
                with open(os.path.join(root, 'drawer', name), 'wb') as f:
                    f.write(data)
            archive = os.path.join(d, 'x.lha')
            subprocess.run([sys.executable, os.path.join(DIST, 'mklha.py'), archive, '25.12.2026', root], check=True)
            listing = subprocess.run(['lha', 'v', archive], capture_output=True, text=True, check=True).stdout
            self.assertIn('-lh5-', listing)
            self.assertNotIn('-lhd-', listing)      # UnArc di OS 3.9 si ferma sulle voci dei cassetti
            subprocess.run(['lha', 'xq', archive], cwd=out, check=True, capture_output=True)
            for name, data in cases.items():
                with self.subTest(name=name), open(os.path.join(out, 'drawer', name), 'rb') as f:
                    self.assertEqual(f.read(), data)


class Readme(unittest.TestCase):
    def test_rules_of_aminet(self):
        with open(os.path.join(DIST, 'ScreenTape.readme'), 'rb') as f:
            data = f.read()
        self.assertNotIn(b'\r', data)
        lines = data.decode('ascii').split('\n')
        self.assertLessEqual(max(map(len, lines)), 78)
        head = dict(re.fullmatch(r'(\w+): +(\S.*)', x).groups() for x in lines[:lines.index('')])
        self.assertTrue(lines[0].startswith('Short:'))
        self.assertLessEqual(len(head['Short']), 40)
        self.assertLessEqual(len(head['Kurz']), 40)
        self.assertRegex(head['Architecture'], r'^m68k-amigaos >= \d\.\d\.\d$')
        self.assertRegex(head['Type'], r'^\w+/\w+$')
        self.assertRegex(head['Uploader'], r'^\S+@\S+\.\S+ \(.+\)$')
        self.assertNotIn('Replaces', head)      # al primo invio Aminet lo rifiuta


if __name__ == '__main__':
    unittest.main()
