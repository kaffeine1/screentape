# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""python3 check_stress.py RECORDING ID...: checks a recording made with several ahistress.

Each block must contain a single ID repeated: if two programs wrote over each other, it does not.
"""
import collections
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'host'))
from screentape.parse import load  # noqa: E402

rec = load(sys.argv[1])
want = {int(x) for x in sys.argv[2:]}
seen, bad, last = collections.Counter(), 0, 0
for n, b in enumerate(rec.audio):
    ids = set(b.data)
    if len(ids) != 1 or not ids <= want or b.time < last:
        bad += 1
        print('blocco', n, 'sbagliato: id', sorted(ids)[:8], 'tempo', b.time)
    seen.update(ids)
    last = b.time
print(rec.frames, 'fotogrammi,', rec.lost_frames, 'persi,', 'completa,' if rec.complete else 'INTERROTTA,', len(rec.audio), 'blocchi, per id', dict(seen))
sys.exit(bool(bad) or set(seen) != want)
