# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the logo of the window About: mklogo.py dist/logo.png amiga/gui/logo.h (needs Pillow)

The result is in git, so that Pillow is not needed to compile. It is on white, with a thin line around
it: so it can also be seen where the windows are dark."""
import sys

from PIL import Image

WIDTH, HEIGHT, MARGIN = 96, 136, 8      # the width is a multiple of 16
LINE = 10                               # the grey of the line


def main(source, target):
    logo = Image.open(source).convert('RGBA')
    h = HEIGHT - 2 * MARGIN
    w = round(logo.width * h / logo.height)
    page = Image.new('RGBA', (WIDTH, HEIGHT), 'white')
    page.alpha_composite(logo.resize((w, h), Image.LANCZOS), ((WIDTH - w) // 2, MARGIN))
    grey = [(v * 15 + 127) // 255 for v in page.convert('L').tobytes()]
    for y in range(HEIGHT):
        for x in range(WIDTH):
            if x in (0, WIDTH - 1) or y in (0, HEIGHT - 1):
                grey[y * WIDTH + x] = LINE
    data = []
    for y in range(HEIGHT):
        for plane in range(4):
            for x in range(0, WIDTH, 8):
                data.append(sum((grey[y * WIDTH + x + i] >> plane & 1) << (7 - i) for i in range(8)))
    with open(target, 'w', encoding='ascii', newline='\n') as f:
        f.write('/* ScreenTape - Copyright (C) 2026 Michele Dipace\n * SPDX-License-Identifier: GPL-3.0-or-later */\n'
                '/* Made by dist/mklogo.py from dist/logo.png: do not edit. Sixteen greys, 0 is black and 15 white;\n'
                ' * for every row its four planes, the lowest bit first. */\n'
                '#define LOGO_WIDTH  %d\n#define LOGO_HEIGHT %d\n#define LOGO_DEPTH  4\n\n'
                'static const unsigned char logo[LOGO_HEIGHT * LOGO_DEPTH * LOGO_WIDTH / 8] = {\n' % (WIDTH, HEIGHT))
        for i in range(0, len(data), 24):
            f.write('    %s,\n' % ','.join(map(str, data[i:i + 24])))
        f.write('};\n')


if __name__ == '__main__':
    main(*sys.argv[1:])
