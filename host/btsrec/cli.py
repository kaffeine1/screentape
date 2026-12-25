"""Riga di comando: python3 -m btsrec info|video ..."""
import argparse

from .parse import load
from .render import render


def info(rec):
    print(f'BTS{rec.version} {rec.width}x{rec.height}, {rec.duration:.2f} s'
          + ('' if rec.complete else ', INTERROTTA'))
    up = rec.updates
    print(f'video: {rec.frames} fotogrammi, {sum(bool(u.rows) for u in up)} con modifiche, '
          f'{rec.lost_frames} persi')
    print(f'audio: {len(rec.audio)} blocchi, {rec.lost_blocks} persi')
    for a in rec.audio:
        print(f'  {a.time:9.3f} s  tipo {a.type}  {a.freq} Hz  vol {a.volume / 65536:.2f}  '
              f'{len(a.data)} byte' + ('  link' if a.link else ''))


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
