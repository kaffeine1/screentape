# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""python3 check_sync.py VIDEO.mp4: distanza tra lampi e bip di synctest nel video montato."""
import subprocess
import sys

import numpy as np

FPS, RATE = 100, 48000


def ffmpeg(*args):
    return subprocess.run(['ffmpeg', '-loglevel', 'error', '-i', sys.argv[1], *args, '-'],
                          check=True, capture_output=True).stdout


# centro della finestra, un pixel per fotogramma
luma = np.frombuffer(ffmpeg('-vf', f'fps={FPS},crop=iw/4:ih/4,scale=1:1', '-pix_fmt', 'gray',
                            '-f', 'rawvideo'), np.uint8).astype(int)
pcm = np.abs(np.frombuffer(ffmpeg('-ac', '1', '-ar', str(RATE), '-f', 's16le'), '<i2').astype(int))
changes = np.flatnonzero(np.abs(np.diff(luma)) > np.ptp(luma) / 2) + 1
loud = pcm > pcm.max() / 3
onsets = [i for i in np.flatnonzero(loud) if not loud[max(0, i - RATE // 5):i].any()]
diffs = []
for o in onsets:
    t = o / RATE
    diffs.append(min((c / FPS - t for c in changes), key=abs) * 1000)
print(len(onsets), 'bip; immagine rispetto al suono, ms:', ' '.join(f'{d:+.0f}' for d in diffs))
sys.exit(1 if not diffs or max(map(abs, diffs)) > 40 else 0)
