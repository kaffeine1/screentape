# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Montaggio di una ripresa in MP4 con ffmpeg."""
import os
import subprocess
import tempfile

from .mix import write_wav

MAX_W, MAX_H = 1920, 1080
SLOWEST = 0.05      # s tra due fotogrammi, se la ripresa non dice quanti ne ha fatti


def scale_for(w, h):
    """Ingrandimento intero, cosi' i pixel restano nitidi."""
    return max(1, min(MAX_W // w, MAX_H // h))


def time_range(rec, start, end):
    end = rec.duration if end is None else min(end, rec.duration)
    if not 0 <= start < end:
        raise ValueError('niente da montare tra questi tempi')
    return start, end


def render(rec, out, start=0.0, end=None, fps=25, scale=None):
    """Scrive `out` con la parte di ripresa tra start ed end, in secondi."""
    start, end = time_range(rec, start, end)
    if not rec.updates and not rec.frames:      # con dei fotogrammi: immagine sempre nera
        raise ValueError('la ripresa non contiene immagini')
    w, h = rec.width, rec.height
    k = scale or scale_for(w, h)

    with tempfile.TemporaryDirectory() as tmp:
        wav = os.path.join(tmp, 'audio.wav')
        write_wav(rec, wav, start, end)
        # yuv420p vuole lati pari. Senza matrice e indicazioni BT.709 i lettori sbagliano i colori
        p = subprocess.Popen(
            ['ffmpeg', '-y', '-loglevel', 'error',
             '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{w}x{h}', '-r', str(fps), '-i', '-',
             '-i', wav,
             '-vf', f'scale={w * k}:{h * k}:flags=neighbor,pad=ceil(iw/2)*2:ceil(ih/2)*2,'
                    'scale=out_color_matrix=bt709:out_range=tv,format=yuv420p,'
                    'setparams=color_primaries=bt709:color_trc=bt709',
             '-c:v', 'libx264', '-crf', '16', '-preset', 'medium',
             '-c:a', 'aac', '-b:a', '160k', '-movflags', '+faststart', out],
            stdin=subprocess.PIPE)
        try:
            # Una modifica e' avvenuta tra il fotogramma prima e quello che la mostra, in media a
            # meta'; lo stesso vale per i fotogrammi del video. Senza anticipo le immagini
            # sarebbero sempre un po' in ritardo sul suono.
            step = rec.duration / rec.frames if rec.frames else 0
            if not rec.complete:        # contati solo i fotogrammi con modifiche
                step = min(step, SLOWEST)
            early = (step + 1 / fps) / 2
            images = rec.images()
            rgb = bytes(w * h * 3)
            nxt = next(images, None)
            for n in range(max(1, round((end - start) * fps))):
                while nxt and nxt[0] <= start + n / fps + early:
                    rgb = nxt[1]
                    nxt = next(images, None)
                p.stdin.write(rgb)
        except BrokenPipeError:
            pass                    # ffmpeg si e' fermato: il motivo l'ha gia' scritto
        except BaseException:
            p.kill()
            raise
        finally:
            try:
                p.stdin.close()
            except BrokenPipeError:
                pass
            p.wait()
        if p.returncode:
            raise RuntimeError(f'ffmpeg e\' uscito con codice {p.returncode}')
