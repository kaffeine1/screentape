# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""The texts of the window, in the languages.

    mkcat.py header ScreenTape.cd VERSION texts.h       the English texts for the C code
    mkcat.py catalogs ScreenTape.cd VERSION DATE DRAWER FILE.ct...
                                                        DRAWER/<language>/ScreenTape.catalog
    mkcat.py check ScreenTape.cd FILE.ct...             only the checks

The .cd and .ct formats are those of CatComp and FlexCat, here always in UTF-8."""
import os
import re
import struct
import sys

# The IANA numbers that locale.library uses for the character sets; 0 is the normal one of the Amiga.
CODESETS = {0: 'latin-1', 5: 'iso8859-2', 7: 'iso8859-5', 10: 'iso8859-7', 12: 'iso8859-9', 2104: 'cp1251'}
# In MUI, each letter of T_KEYS opens its choice; those of the buttons follow a _.
KEYED = 'T_DRAWER', 'T_NAME', 'T_QUALITY', 'T_LENGTH', 'T_VIDEO', 'T_STOP_KEY'
BUTTONS = 'T_DRAW', 'T_RECORD', 'T_STOP', 'T_PLAY', 'T_OPEN_DRAWER'
FILE_NAMES = 'T_SCREEN_NAME', 'T_AREA_NAME'


class Problem(Exception):
    pass


def lines_of(path):
    with open(path, encoding='utf-8') as f:
        return f.read().split('\n')


def read_cd(path):
    """[(name, shortest, longest, English)], in the order of the numbers."""
    out, lines, i = [], lines_of(path), 0
    while i < len(lines):
        line = lines[i]
        i += 1
        if not line or line[0] in ';#':
            continue
        m = re.fullmatch(r'(\w+) \(/(\d*)/(\d*)\)', line)
        if not m:
            raise Problem(f'{path}:{i}: {line}')
        out.append((m[1], int(m[2] or 0), int(m[3] or 10000), lines[i]))
        i += 1
    return out


def read_ct(path):
    """(language, number of the character set, {name: text})"""
    head, texts, lines, i = {}, {}, lines_of(path), 0
    while i < len(lines):
        line = lines[i]
        i += 1
        if line.startswith('## '):
            key, _, value = line[3:].partition(' ')
            head[key] = value.strip()
        elif line and line[0] not in ';#':
            if not re.fullmatch(r'\w+', line) or line in texts:
                raise Problem(f'{path}:{i}: {line}')
            texts[line] = lines[i]
            i += 1
    return head['language'], int(head['codeset']), texts


def plain(text):
    """Without the sequences: \\n, \\33 (the ESC character) and \\\\."""
    def one(m):
        if m[1] not in ('n', '33', '\\'):
            raise Problem(f'sequenza sconosciuta \\{m[1]}: {text}')
        return {'n': '\n', '33': '\33', '\\': '\\'}[m[1]]
    return re.sub(r'\\(33|.|$)', one, text)


def check(cd, path):
    """The errors of a translation, one line each."""
    language, codeset, texts = read_ct(path)
    bad = [f'{name}: manca' for name, *_ in cd if name not in texts]
    bad += [f'{name}: non esiste in ScreenTape.cd' for name in texts if name not in {c[0] for c in cd}]
    if bad:
        return bad
    for name, low, high, english in cd:
        text = plain(texts[name])
        reference = plain(english)
        if not low <= len(text) <= high or not text.strip():
            bad.append(f'{name}: {len(text)} caratteri, da {max(low, 1)} a {high}')
        try:
            text.encode(CODESETS[codeset])
        except UnicodeEncodeError as e:
            bad.append(f'{name}: {text[e.start]!r} non esiste in {CODESETS[codeset]}')
        if re.findall(r'%+[a-z0-9]*', text) != re.findall(r'%+[a-z0-9]*', reference):
            bad.append(f'{name}: gli stessi % nello stesso ordine: {reference!r}')
        if re.findall('\33.', text) != re.findall('\33.', reference):
            bad.append(f'{name}: le stesse sequenze \\33: {english}')
        if text.count('|') != reference.count('|') or text.count('|*_') != reference.count('|*_'):
            bad.append(f'{name}: gli stessi pulsanti: {english}')
        if (text.count('_') if name not in FILE_NAMES else 0) != reference.count('_'):
            bad.append(f'{name}: _ davanti alla lettera del tasto, come in: {english}')
        if text != text.strip(' ') and english == english.strip(' ') or reference[-1] == ' ' != text[-1] \
                or (reference[-1] == '\n') != (text[-1] == '\n'):
            bad.append(f'{name}: spazi o fine riga diversi da: {english!r}')
        for buttons in [text] if '|' in reference else []:
            letters = re.findall('_(.)', buttons.lower())
            if len(set(letters)) != len(letters):
                bad.append(f'{name}: due pulsanti con la stessa lettera')
        width = 50 if name == 'T_READY' else 54 if name.startswith('T_HELP_') else 1000
        for line in text.split('\n'):
            if len(re.sub('\33.', '', line).replace('%s', 'Amiga F10')) > width:
                bad.append(f'{name}: riga di piu\' di {width} caratteri: {line}')
    for name in FILE_NAMES:
        if not re.fullmatch(r'[A-Za-z]+', texts[name]):
            bad.append(f'{name}: e\' il nome di un file, solo lettere da A a Z')
    keys = texts['T_KEYS']
    for key, name in zip(keys, KEYED):
        if key not in texts[name].lower():
            bad.append(f'T_KEYS: "{key}" non e\' in "{texts[name]}"')
    letters = keys + ''.join(texts[name].partition('_')[2][:1].lower() for name in BUTTONS)
    if len(set(letters)) != len(KEYED + BUTTONS) or letters != letters.lower() or not letters.isalpha():
        bad.append(f'T_KEYS e i pulsanti: {len(KEYED + BUTTONS)} lettere minuscole diverse, non {letters}')
    return bad


def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + b'\0' * (len(data) & 1)


def number(version):
    major, minor = map(int, version.split('.'))
    return major * 100 + minor


def catalog(cd, path, version, date):
    """An IFF CTLG file. The version is that of ScreenTape: one of another version does not count."""
    language, codeset, texts = read_ct(path)
    strings = b''
    for i, (name, *_) in enumerate(cd):
        s = plain(texts[name]).encode(CODESETS[codeset]) + b'\0'
        strings += struct.pack('>II', i, len(s)) + s + b'\0' * (-len(s) % 4)
    body = b'CTLG' + chunk(b'FVER', f'$VER: ScreenTape.catalog {number(version)}.0 ({date})\0'.encode())
    body += chunk(b'LANG', language.encode('latin-1') + b'\0')
    body += chunk(b'CSET', struct.pack('>8I', codeset, *[0] * 7)) + chunk(b'STRS', strings)
    return language, chunk(b'FORM', body)


def header(cd, version):
    out = ['/* Made by dist/mkcat.py from catalogs/ScreenTape.cd. */',
           f'#define CATALOG_VERSION {number(version)}', 'enum Text {']
    out += [f'    {name},' for name, *_ in cd]
    first = next(name for name, *_ in cd if name.startswith('M_'))
    out += ['    TEXTS,', f'    FIRST_MESSAGE = {first}', '};', '#ifdef WITH_TEXTS',
            'static const char *const english[TEXTS] = {']
    for *_, text in cd:
        plain(text)
        out.append('    "' + text.replace('"', '\\"') + '",')
    return '\n'.join(out + ['};', '#endif', ''])


def main(what, cd_path, *args):
    cd = read_cd(cd_path)
    if what == 'header':
        with open(args[1], 'w', encoding='ascii') as f:
            f.write(header(cd, args[0]))
        return 0
    version, date, folder = args[:3] if what == 'catalogs' else (None,) * 3
    failed = 0
    for path in args[3 if version else 0:]:
        for line in check(cd, path):
            print(f'{path}: {line}', file=sys.stderr)
            failed = 1
        if version and not failed:
            language, data = catalog(cd, path, version, date)
            os.makedirs(os.path.join(folder, language), exist_ok=True)
            with open(os.path.join(folder, language, 'ScreenTape.catalog'), 'wb') as f:
                f.write(data)
    return failed


if __name__ == '__main__':
    try:
        sys.exit(main(*sys.argv[1:]))
    except Problem as e:
        sys.exit(str(e))
