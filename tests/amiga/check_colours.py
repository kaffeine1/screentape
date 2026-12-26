# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""python3 check_colours.py RECORDING: the colours recorded from colscreen, beside the real ones."""
import sys

from screentape.parse import load

BARS = 0x000000, 0xffffff, 0xff0000, 0x00ff00, 0x0000ff, 0xc87828, 0x3c5a78, 0x808080

rec = load(sys.argv[1])
_, rgb = next(rec.images())
worst = 0
for i, want in enumerate(BARS):
    at = (rec.height // 2 * rec.width + rec.width // 8 * i + rec.width // 16) * 3
    got = rgb[at:at + 3]
    worst = max(worst, *(abs(a - b) for a, b in zip(got, want.to_bytes(3, 'big'))))
    print(f'{want:06x} {got.hex()}')
print(f'{rec.width}x{rec.height}, differenza massima {worst}')
sys.exit(worst > 12)            # 5 bits per colour: steps of 8
