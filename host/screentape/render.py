# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Making the MP4 video of a recording with ffmpeg."""
import os
import subprocess
import tempfile

from .mix import write_wav

MAX_W, MAX_H = 1920, 1080
SLOWEST = 0.05      # s between two frames, if the recording does not say how many it made


def scale_for(w, h):
    """Whole number scale factor, so the pixels stay sharp."""
    return max(1, min(MAX_W // w, MAX_H // h))


def time_range(rec, start, end):
    end = rec.duration if end is None else min(end, rec.duration)
    if not 0 <= start < end:
        raise ValueError('nothing between these times')
    return start, end


def render(rec, out, start=0.0, end=None, fps=25, scale=None):
    """Writes `out` with the part of the recording between start and end, in seconds."""
    start, end = time_range(rec, start, end)
    if not rec.updates and not rec.frames:      # with some frames: picture always black
        raise ValueError('the recording has no pictures')
    w, h = rec.width, rec.height
    k = scale or scale_for(w, h)

    with tempfile.TemporaryDirectory() as tmp:
        wav = os.path.join(tmp, 'audio.wav')
        write_wav(rec, wav, start, end)
        # yuv420p wants even sides. Without the BT.709 matrix and tags players get the colours wrong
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
            # A change happened between the frame before and the one that shows it, on average
            # halfway; the same goes for the frames of the video. Without showing them early,
            # the pictures would always be a little behind the sound.
            step = rec.duration / rec.frames if rec.frames else 0
            if not rec.complete:        # only the frames with changes are counted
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
            pass                    # ffmpeg has stopped: it has already written why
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
            raise RuntimeError(f'ffmpeg ended with code {p.returncode}')
