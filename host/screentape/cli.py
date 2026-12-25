# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Riga di comando: python3 -m screentape info|video|audio ..."""
import argparse
import os
import sys

from .mix import segments, write_wav
from .parse import load
from .render import render, time_range


def info(rec, blocks):
    print(f'BTS{rec.version} {rec.width}x{rec.height}, {rec.duration:.2f} s'
          + ('' if rec.complete else ', CUT SHORT'))
    up = rec.updates
    print(f'video: {rec.frames} frames, {sum(bool(u.rows) for u in up)} with changes, '
          f'{rec.lost_frames} lost')
    segs = segments(rec.audio)
    print(f'audio: {len(rec.audio)} blocks, {rec.lost_blocks} lost, {len(segs)} sounds')
    for s in segs if blocks else segs[:20]:
        print(f'  {s.start:9.3f} - {s.end:9.3f} s  {s.freq} Hz, {len(s.parts)} blocks, '
              f'speed {s.speed * 100:.3f}%')
    if len(segs) > 20 and not blocks:
        print(f'  ... and {len(segs) - 20} more (--blocks shows them all)')
    if blocks:
        for a in rec.audio:
            print(f'  {a.time:9.3f} s  type {a.type}  {a.freq} Hz  vol {a.volume / 65536:.2f}  '
                  f'{len(a.data)} bytes  request {a.request:08x}  link {a.link:08x}')


def positive(text):
    n = int(text)
    if n < 1:
        raise argparse.ArgumentTypeError('must be at least 1')
    return n


def main(argv=None):
    ap = argparse.ArgumentParser(prog='screentape', description='Tools for the recordings of ScreenTape')
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('info', help='show what a recording contains')
    p.add_argument('file')
    p.add_argument('--blocks', action='store_true', help='list all sounds and every block')
    v = sub.add_parser('video', help='make an MP4 video of the recording (needs ffmpeg)')
    v.add_argument('--fps', type=positive, default=25)
    v.add_argument('--scale', type=positive, help='whole number to enlarge by (default: the most that fits 1920x1080)')
    a = sub.add_parser('audio', help='write only the sound, as WAV')
    for p in v, a:
        p.add_argument('file')
        p.add_argument('out')
        p.add_argument('--start', type=float, default=0.0, help='seconds to skip at the start')
        p.add_argument('--end', type=float, help='second to stop at')
    args = ap.parse_args(argv)

    try:
        if args.cmd != 'info' and os.path.exists(args.out) and os.path.samefile(args.file, args.out):
            raise ValueError('the file to write is the recording itself')
        rec = load(args.file)
        if args.cmd == 'info':
            info(rec, args.blocks)
        elif args.cmd == 'video':
            render(rec, args.out, args.start, args.end, args.fps, args.scale)
        else:
            write_wav(rec, args.out, *time_range(rec, args.start, args.end))
    except (ValueError, OSError, RuntimeError) as e:
        print(f'screentape: {e}', file=sys.stderr)
        return 1
    return 0
