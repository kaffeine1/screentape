# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""The archive opens with another program, and the .readme follows the rules of Aminet."""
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


def only(name, system):
    """The text of one system, as the Makefile makes it."""
    with open(os.path.join(DIST, name), 'rb') as f:
        lines = f.read().split(b'\n')
    mark = b'@OS' + system.encode() + b' '
    return b'\n'.join(x[len(mark):] if x.startswith(mark) else x for x in lines
                      if x.startswith(mark) or not re.match(rb'@OS\d ', x))


class Archive(unittest.TestCase):
    @unittest.skipUnless(shutil.which('lha'), 'manca lha')
    def test_other_program_reads_it(self):
        r = random.Random(1)
        deep = b''.join(bytes([i]) * int(1.7 ** i) for i in range(20))     # codes over 16 bits
        with open(__file__, 'rb') as f:
            text = f.read()
        cases = {
            'empty': b'', 'one': b'a', 'two': b'ab', 'same': b'a' * 100000, 'pair': b'ab' * 40000,
            'noise': r.randbytes(70000), 'few': bytes(r.choices(b'xyz', k=50000)),
            'far': (x := r.randbytes(8192)) + x + b'!' + x, 'deep': bytes(r.sample(deep, len(deep))),
            'text': text * 3,
            'zeros': b''.join(bytes([0, n, n + 2, n + 21, 255 - n]) for n in range(100)) * 5,
            'block': bytes(r.choices(range(256), k=16384)), 'français'[:4]: b'dir' * 9}
        for n in range(17, 23):         # runs of 17-22 symbols never used in the table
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
            self.assertNotIn('-lhd-', listing)      # UnArc of OS 3.9 stops at drawer entries
            subprocess.run(['lha', 'xq', archive], cwd=out, check=True, capture_output=True)
            for name, data in cases.items():
                with self.subTest(name=name), open(os.path.join(out, 'drawer', name), 'rb') as f:
                    self.assertEqual(f.read(), data)


class Logo(unittest.TestCase):
    def test_header_is_up_to_date(self):
        try:
            import PIL  # noqa: F401
        except ImportError:
            self.skipTest('needs Pillow')
        with tempfile.TemporaryDirectory() as d:
            made = os.path.join(d, 'logo.h')
            subprocess.run([sys.executable, os.path.join(DIST, 'mklogo.py'), os.path.join(DIST, 'logo.png'), made],
                           check=True)
            with open(made) as a, open(os.path.join(HERE, '..', 'amiga', 'gui', 'logo.h')) as b:
                self.assertEqual(a.read(), b.read())


class Readme(unittest.TestCase):
    def test_rules_of_aminet(self):
        for system, architecture in ('3', 'm68k-amigaos'), ('4', 'ppc-amigaos'):
            with self.subTest(system=system):
                self.check(only('ScreenTape.readme', system), architecture)

    def check(self, data, architecture):
        self.assertNotIn(b'\r', data)
        self.assertNotIn(b'@OS', data)
        self.assertIn(b'\n  @SOURCE@\n', data)      # the GPL wants it: the archive has only the programs
        data = data.replace(b'@SOURCE@', b'https://github.com/kaffeine1/screentape/tree/v0.12')
        lines = data.decode('ascii').split('\n')
        self.assertLessEqual(max(map(len, lines)), 78)
        head = dict(re.fullmatch(r'(\w+): +(\S.*)', x).groups() for x in lines[:lines.index('')])
        self.assertTrue(lines[0].startswith('Short:'))
        self.assertLessEqual(len(head['Short']), 40)
        self.assertLessEqual(len(head['Kurz']), 40)
        self.assertRegex(head['Architecture'], '^' + architecture + r' >= \d\.\d\.\d$')
        self.assertRegex(head['Type'], r'^\w+/\w+$')
        self.assertRegex(head['Uploader'], r'^\S+@\S+\.\S+ \(.+\)$')
        self.assertNotIn('Replaces', head)      # Aminet refuses it on a first upload

    def test_each_system_has_its_own_lines(self):
        for name in 'ScreenTape.readme', 'ScreenTape.guide':
            with self.subTest(name=name):
                three, four = (only(name, x).decode('ascii') for x in '34')
                self.assertNotIn('@OS', three + four)
                self.assertNotRegex(three + four, r'source/|drawer (@\{b\})?source|in the archive')
                self.assertEqual((three.count('@SOURCE@'), four.count('@SOURCE@')), (1, 1))
                self.assertNotRegex(three, 'ReAction|Sam460|AmigaOS 4')
                self.assertNotRegex(four, r'MUI|Vampire|680[2-8]0|AGA|cybergraphics|AmigaOS 3')


if __name__ == '__main__':
    unittest.main()
