# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Le lingue della finestra: ogni traduzione e' completa e i cataloghi si rileggono uguali."""
import glob
import importlib.util
import os
import re
import struct
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..')
CD = os.path.join(ROOT, 'catalogs', 'ScreenTape.cd')
spec = importlib.util.spec_from_file_location('mkcat', os.path.join(ROOT, 'dist', 'mkcat.py'))
mkcat = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mkcat)


def chunks(data):
    while data:
        name, size = struct.unpack('>4sI', data[:8])
        yield name, data[8:8 + size]
        data = data[8 + size + size % 2:]


def strings(data):
    """Come li legge locale.library: numero, lunghezza, testo fino a un multiplo di 4."""
    out = {}
    while data:
        i, size = struct.unpack('>II', data[:8])
        assert data[8:8 + size].index(0) == size - 1
        out[i] = data[8:8 + size - 1]
        data = data[8 + (size + 3) // 4 * 4:]
    return out


class Catalogs(unittest.TestCase):
    def setUp(self):
        self.cd = mkcat.read_cd(CD)
        self.files = sorted(glob.glob(os.path.join(ROOT, 'catalogs', '*.ct')))

    def test_every_translation(self):
        self.assertGreater(len(self.files), 0)
        for path in self.files:
            with self.subTest(file=os.path.basename(path)):
                self.assertEqual(mkcat.check(self.cd, path), [])

    def test_catalogs(self):
        languages = set()
        for path in self.files:
            with self.subTest(file=os.path.basename(path)):
                language, codeset, texts = mkcat.read_ct(path)
                folder, data = mkcat.catalog(self.cd, path, '0.10', '25.12.2026')
                self.assertEqual(folder, language)
                languages.add(language)
                (form, body), = chunks(data)
                self.assertEqual((form, body[:4]), (b'FORM', b'CTLG'))
                parts = dict(chunks(body[4:]))
                self.assertEqual(parts[b'FVER'], b'$VER: ScreenTape.catalog 10.0 (25.12.2026)\0')
                self.assertEqual(parts[b'LANG'], language.encode('latin-1') + b'\0')
                self.assertEqual(struct.unpack('>I28x', parts[b'CSET'])[0], codeset)
                found = strings(parts[b'STRS'])
                self.assertEqual(len(found), len(self.cd))
                for i, (name, *_) in enumerate(self.cd):
                    self.assertEqual(found[i].decode(mkcat.CODESETS[codeset]), mkcat.plain(texts[name]))
        self.assertEqual(len(languages), len(self.files))

    def test_mistakes_are_found(self):
        with open(self.files[0], encoding='utf-8') as f:
            good = f.read()
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'x.ct')
            for pattern, new in ((r'\nT_NAME\n.*', ''), (r'\nT_FACTS\n.*', r'\nT_FACTS\n%s s, %ld'),
                                 (r'\nT_STOP\n.*', r'\nT_STOP\nStop'), (r'\nT_KEYS\n.*', r'\nT_KEYS\naaaaaa'),
                                 (r'\nT_NAME\n.*', r'\nT_NAME\nun nome troppo lungo'), (r'\nT_NAME\n.*', r'\nT_NAME\nИмя'),
                                 (r'\nT_READY\n.*', r'\nT_READY\nPronto'), (r'\nT_AREA_NAME\n.*', r'\nT_AREA_NAME\nZona 1'),
                                 (r'\nT_EXISTS_BUTTONS\n.*', r'\nT_EXISTS_BUTTONS\n_Si|*_Sospendi')):
                with self.subTest(new=new):
                    text, n = re.subn(pattern, new.replace('\\n', '\n'), good)
                    self.assertEqual(n, 1)
                    with open(path, 'w', encoding='utf-8') as f:
                        f.write(text)
                    self.assertNotEqual(mkcat.check(self.cd, path), [])


if __name__ == '__main__':
    unittest.main()
