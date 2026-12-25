"""Riga di comando: python3 -m btsrec info|video ..."""
import argparse

from .parse import load
from .render import render


def info(rec):
    fr = rec.frames
    print(rec.width, rec.height, 'frames', len(fr), 'from', round(fr[0].time, 2),
          'to', round(fr[-1].time, 2), 'changed', sum(f.changed > 0 for f in fr))
    gaps = [b.time - a.time for a, b in zip(fr, fr[1:])]
    print('max gap ms', round(max(gaps) * 1000), 'mean', round(sum(gaps) / len(gaps) * 1000))
    for a in rec.audio:
        print(round(a.time, 3), 'type', a.type, a.freq, 'Hz vol', hex(a.volume),
              len(a.data), 'bytes link', bool(a.link))


def main(argv=None):
    ap = argparse.ArgumentParser(prog='btsrec', description='Strumenti per le riprese btsrec')
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('info', help='mostra cosa contiene una ripresa')
    p.add_argument('file')
    p = sub.add_parser('video', help='monta la ripresa in MP4 (serve ffmpeg)')
    p.add_argument('file')
    p.add_argument('out')
    args = ap.parse_args(argv)

    rec = load(args.file)
    if args.cmd == 'info':
        info(rec)
    else:
        dur, peak = render(rec, args.out)
        print('audio s', round(dur, 2), 'peak', peak)
    return 0
