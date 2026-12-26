# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""The part of the GUI that does not need an Amiga: names, arguments, messages."""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
AMIGA = os.path.join(HERE, '..', 'amiga')
GUI = os.path.join(AMIGA, 'gui')
MKCAT = os.path.join(HERE, '..', 'dist', 'mkcat.py')
CD = os.path.join(HERE, '..', 'catalogs', 'ScreenTape.cd')
CC = shutil.which(os.environ.get('CC', 'cc'))

SPECIAL = "#?()|~[]%'*"


def read_args(line):
    """The words of a command line, split the way ReadArgs() does."""
    assert line.endswith('\n')
    words, i = [], 0
    line = line[:-1]
    while i < len(line):
        if line[i] == ' ':
            i += 1
        elif line[i] == '"':
            word, i = '', i + 1
            while line[i] != '"':
                if line[i] == '*':
                    i += 1
                    assert line[i] in '"*', 'sequenza sconosciuta'
                word += line[i]
                i += 1
            i += 1
            words.append(word)
        else:
            j = line.find(' ', i)
            j = len(line) if j < 0 else j
            words.append(line[i:j])
            i = j
    return words


def matches(pattern, title):
    """The little of AmigaDOS that is needed: ' escapes, ? one character, #? anything."""
    out, i = '', 0
    while i < len(pattern):
        c = pattern[i]
        if c == "'":
            i += 1
            out += re.escape(pattern[i])
        elif pattern[i:i + 2] == '#?':
            i += 1
            out += '.*'
        elif c == '?':
            out += '.'
        else:
            assert c not in SPECIAL, c
            out += re.escape(c)
        i += 1
    return re.fullmatch(out, title, re.I | re.S) is not None


@unittest.skipUnless(CC, 'compilatore C non trovato')
class Gui(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        d = tempfile.TemporaryDirectory()
        cls.addClassCleanup(d.cleanup)
        cls.dir = d.name
        cls.exe = os.path.join(d.name, 'logic')
        subprocess.run([sys.executable, MKCAT, 'header', CD, '9.9', os.path.join(d.name, 'texts.h')], check=True)
        subprocess.run([CC, '-O1', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        '-I', GUI, '-I', d.name, '-I', os.path.join(HERE, '..', 'common'), '-o', cls.exe,
                        os.path.join(HERE, 'gui_logic.c'), os.path.join(GUI, 'logic.c'),
                        os.path.join(GUI, 'text.c')], check=True)

    def call(self, what, *args, translated=0, fails=False):
        r = subprocess.run([self.exe, what, str(translated), *map(str, args)], capture_output=True, text=True)
        self.assertEqual(r.returncode, 1 if fails else 0, r.stderr)
        return r.stdout

    def test_names(self):
        for title, name in (('Say', 'Say'), ('Work:Foto/una casa.iff', 'Work-Foto-una-casa-i'),
                            ('  "Prova" *2*  ', 'Prova-2'), ('***', ''), ('', ''), ('à', '')):
            self.assertEqual(self.call('name', title), name)
        for name, bare in (('Say-01', 'Say'), ('Say-123', 'Say'), ('Say-1', 'Say-1'), ('-01', '-01'),
                           ('Say01', 'Say01'), ('2026', '2026'), ('', '')):
            self.assertEqual(self.call('strip', name), bare)
        for name, full in ('a', 'a.dat'), ('a.dat', 'a.dat'), ('a.DAT', 'a.DAT'), ('.da', '.da.dat'):
            self.assertEqual(self.call('suffix', name, 100), full)
        self.assertEqual(self.call('suffix', 'abcdef', 10), 'abcdef')
        for name, typed, base in (('Say-01', 0, 'Say'), ('film.dat', 1, 'film'), ('2026-12-25', 1, '2026-12-25'),
                                  ('film-02.DAT', 0, 'film'), ('', 0, '')):
            self.assertEqual(self.call('next', name, typed), base)

    def test_command(self):
        self.assertEqual(self.call('command', 1000, 'RAM:a.dat', 3600, 20), '"RAM:a.dat" 3600 20 HOTKEY "Amiga R"\n')
        self.assertEqual(self.call('command', 1000, 'RAM:a.dat', 10, 25, 'Say'),
                         '"RAM:a.dat" 10 25 WINDOW "Say" HOTKEY "Amiga R"\n')

    def test_video_name(self):
        """Next to the recording, and never longer than the 30 characters of old disks."""
        for recording, n, video in (
                ('Work:Film/Say-01.dat', 1, 'Work:Film/Say-01.mp4'), ('Work:Film/Say-01.dat', 2, 'Work:Film/Say-01-2.mp4'),
                ('RAM:a.DAT', 1, 'RAM:a.mp4'), ('RAM:x.dat/film', 1, 'RAM:x.dat/film.mp4'), ('.dat', 1, '.mp4'),
                ('W:' + 'n' * 26 + '.dat', 1, 'W:' + 'n' * 26 + '.mp4'),
                ('W:' + 'n' * 26 + '.dat', 9, 'W:' + 'n' * 24 + '-9.mp4'),
                ('W:' + 'n' * 26 + '.dat', 10, 'W:' + 'n' * 23 + '-10.mp4'),
                ('W:' + 'n' * 26 + '.dat', 123, 'W:' + 'n' * 22 + '-123.mp4'),
                ('W:' + 'n' * 50 + '.dat', 2, 'W:' + 'n' * 50 + '-2.mp4')):
            with self.subTest(recording=recording, n=n):
                self.assertEqual(self.call('video', 256, recording, n), video)
        self.assertEqual(self.call('video', 10, 'RAM:a.dat', 1), 'RAM:a.mp4')
        self.call('video', 9, 'RAM:a.dat', 1, fails=True)

    def test_recording_of_a_video(self):
        for file, places in (('Work:a/Say-01.dat', ['Work:a/Say-01.dat']), ('RAM:film', ['RAM:film']),
                             ('Work:a/Say-01.mp4', ['Work:a/Say-01.dat']),
                             ('Work:a/Say-01-2.MP4', ['Work:a/Say-01-2.dat', 'Work:a/Say-01.dat']),
                             ('W:x-123.mp4', ['W:x-123.dat', 'W:x.dat']), ('W:x-1.mp4', ['W:x-1.dat']),
                             ('W:-2.mp4', ['W:-2.dat']), ('W:d/-2.mp4', ['W:d/-2.dat']), ('22.mp4', ['22.dat'])):
            with self.subTest(file=file):
                for n, place in enumerate(places, 1):
                    self.assertEqual(self.call('recording', 256, file, n), place)
                self.call('recording', 256, file, len(places) + 1, fails=True)
        self.assertEqual(self.call('recording', 8, 'W:a.mp4', 1), 'W:a.dat')
        self.call('recording', 7, 'W:a.mp4', 1, fails=True)

    def test_video_of_a_long_name(self):
        """The name shortened by video_name() is recognised from that of the recording."""
        long = 'RAM:abcdefghijklmnopqrstuvwxyz.dat'
        for n in 2, 9, 10, 123:
            self.assertEqual(self.call('of', self.call('video', 256, long, n), long), 'yes')
        for file, recording, answer in (('RAM:ABCDEFGHIJKLMNOPQRSTUVWX-2.MP4', long, 'yes'),
                                        ('RAM:abcdefghijklmnopqrstuvwx.mp4', long, 'no'),
                                        ('RAM:abcdefghijklmnopqrstuvwx-1.mp4', long, 'no'),
                                        ('RAM:abcdefghijklmnopqrstuvwy-2.mp4', long, 'no'),
                                        ('RAM:a-2.mp4', 'RAM:a.dat', 'yes'), ('RAM:a-2.mp4', 'RAM:a.txt', 'no'),
                                        ('RAM:a_2.mp4', 'RAM:a.dat', 'no'), ('RAM:-2.mp4', 'RAM:.dat', 'yes'),
                                        ('.mp4', '.dat', 'no'), ('a@-2.mp4', 'a`.dat', 'no')):
            with self.subTest(file=file):
                self.assertEqual(self.call('of', file, recording), answer)

    def test_video_command(self):
        a, b = 'Work:una "strana" *cartella*/x.dat', 'Work:una "strana" *cartella*/x-2.mp4'
        line = self.call('make', 500, a, b)
        self.assertEqual(read_args(line), [a, 'TO', b])
        self.assertEqual(self.call('make', len(line) + 1, a, b), line)
        self.call('make', len(line), a, b, fails=True)

    def test_area(self):
        """The box between two corners, in any order, stays inside the screen."""
        for corners, area in (((100, 50, 419, 289), (100, 50, 320, 240)), ((419, 289, 100, 50), (100, 50, 320, 240)),
                              ((100, 289, 419, 50), (100, 50, 320, 240)), ((-5, -9, 2000, 900), (0, 0, 1280, 720)),
                              ((1264, 704, 5000, 5000), (1264, 704, 16, 16)),
                              ((100, 100, 399, 111), (100, 100, 300, 12)), ((8, 9, 11, 99), (8, 9, 4, 91))):
            with self.subTest(corners=corners):
                words = read_args(self.call('area', *corners, 1280, 720))
                self.assertEqual(words, ['RAM:a', '5', '20', 'LEFT', str(area[0]), 'TOP', str(area[1]),
                                         'WIDTH', str(area[2]), 'HEIGHT', str(area[3]),
                                         'HOTKEY', 'Amiga Esc'])
        for click in (100, 100, 100, 100), (100, 100, 114, 114), (100, 100, 399, 102), (1278, 0, 5000, 99):
            self.call('area', *click, 1280, 720, fails=True)

    def test_any_title_and_file_arrive(self):
        titles = ['Say', 'Work:  43% full, 1.2G free', 'a "b" *c* \'d\'', SPECIAL, 'x=y;z', "~(#?)",
                  'lungo ' * 40, '#' * 200, 'x' * 119 + '#', 'x' * 118 + '#', 'riga\nspezzata\x1b']
        for title in titles:
            with self.subTest(title=title):
                file = 'Work:una "strana" *cartella*/x.dat'
                words = read_args(self.call('command', 1000, file, 5, 20, title))
                self.assertEqual(words[:4], [file, '5', '20', 'WINDOW'])
                self.assertEqual(words[5:], ['HOTKEY', 'Amiga R'])
                self.assertLessEqual(len(words[4]) * 2 + 2, 256)
                self.assertTrue(matches(words[4], title))
                self.assertFalse(matches(words[4], 'altro ' + title))

    def test_numbers_in_titles_may_change(self):
        for before, after in (('Canzone 9:59', 'Canzone 10:00'), ('Work  43% full', 'Work  100% full'),
                              ('x' * 118 + '12', 'x' * 118 + '3')):
            with self.subTest(title=before):
                pattern = read_args(self.call('command', 1000, 'RAM:a', 5, 20, before))[4]
                self.assertTrue(matches(pattern, before))
                self.assertTrue(matches(pattern, after))
                self.assertFalse(matches(pattern, 'Say'))

    def test_command_too_long(self):
        whole = self.call('command', 1000, 'RAM:a.dat', 5, 20, 'Say')
        self.assertEqual(self.call('command', len(whole) + 1, 'RAM:a.dat', 5, 20, 'Say'), whole)
        self.call('command', len(whole), 'RAM:a.dat', 5, 20, 'Say', fails=True)

    def test_result(self):
        path = os.path.join(self.dir, 'x.dat')
        head = struct.pack('>8I', 0x42545332, 2, 394, 295, 709379, 0, 0, 0)
        done = struct.pack('>4s7I', b'DONE', 24, 709379 * 11 + 400000, 164, 3, 18, 1, 0)
        with open(path, 'wb') as f:
            f.write(head + b'dati' * 10 + done)
        self.assertEqual(self.call('result', path), '12 164 3 18 1')
        with open(path, 'wb') as f:
            f.write(head + b'dati' * 10)
        self.call('result', path, fails=True)

    def test_every_message_is_translated(self):
        """Every sentence the programs can say is in ScreenTape.cd, or is skipped on purpose."""
        found = set()
        for name in 'main.c', 'hotkey.c', 'video.c':
            with open(os.path.join(AMIGA, 'src', name)) as f:
                source = f.read()
            for pattern in r'say\("((?:[^"\\]|\\.)*)"\)', r'return "((?:[^"\\]|\\.)*)";':
                found.update(re.findall(pattern, source))
            for block in re.findall(r'patch_error\[\] = \{(.*?)\};', source, re.S):
                found.update(re.findall(r'"((?:[^"\\]|\\.)*)"', block))
        self.assertGreater(len(found), 15)
        with open(os.path.join(HERE, '..', 'mp4', 'movie.c')) as f:
            video = re.findall(r'return "([^"]*)";', f.read())
        self.assertGreater(len(video), 10)
        for message in video:
            line = f'screentape-mp4: {message}\n'
            with self.subTest(message=message):
                self.assertEqual(self.call('report', 500, line), message)
                self.assertEqual(self.call('report', 500, line, translated=1), f'<{message}>')
        for message in found:
            message = message.replace('\\"', '"')
            with self.subTest(message=message):
                line = f'screentape-rec: {message}\n'
                self.assertEqual(self.call('report', 500, line), '' if message.startswith('stopped') else message)
                if not message.startswith('stopped'):
                    self.assertEqual(self.call('report', 500, line, translated=1), f'<{message}>')

    def test_report(self):
        good = ('screentape-rec: stopped\n164 frames 394x295 in 11 s, worst frame 345 ms\n'
                'RAM:demo.dat: 289 KB, 18 audio blocks, buffers used up to 2% audio, 4% video\n')
        self.assertEqual(self.call('report', 500, good), '')
        full = 'screentape-rec: the window has been closed\nWork:a.dat: disk is full\n' + good
        self.assertEqual(self.call('report', 500, full), 'the window has been closed\nWork:a.dat: disk is full')
        self.assertEqual(self.call('report', 10, full), 'the windo')
        self.assertEqual(self.call('short', full), 'no')
        with open(os.path.join(AMIGA, 'src', 'main.c')) as f:
            said = re.search(r'say\("(the recording stops there[^"]*)"\)', f.read())
        self.assertEqual(self.call('short', f'Work:a.dat: disk is full\nscreentape-rec: {said[1]}\n'), 'yes')
        self.assertEqual(self.call('report', 500, ''), '')
        self.assertEqual(self.call('report', 500, 'RAM:a.mp4: 12 s, 23 pictures, with sound, 257 KB\n'), '')


if __name__ == '__main__':
    unittest.main()
