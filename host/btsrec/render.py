"""Montaggio di una ripresa in MP4 con ffmpeg.

Limiti ereditati dal prototipo: solo audio 16 bit mono, blocchi messi uno
dietro l'altro, finestre fino a 426x320.
"""
import array
import subprocess
import sys
import wave

LEAD, TAIL, FPS = 1.0, 1.2, 25


def render(rec, out):
    """Scrive `out` e `out`.wav. Restituisce (secondi di audio, picco)."""
    W, H, audio, frames = rec
    pcm = b''.join(b.data for b in audio)
    rate = audio[0].freq
    s = array.array('h')
    s.frombytes(pcm)
    if sys.byteorder == 'little':
        s.byteswap()
    start = audio[0].time
    dur = len(s) / rate
    total = LEAD + start + dur + TAIL
    peak = max(abs(x) for x in s)

    full = (array.array('h', bytes(2 * int((LEAD + start) * rate))) + s
            + array.array('h', bytes(2 * int(TAIL * rate))))
    with wave.open(out + '.wav', 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(full.tobytes())

    p = subprocess.Popen(
        ['ffmpeg', '-y', '-loglevel', 'error',
         '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
         '-i', out + '.wav',
         '-vf', f'scale={W*3}:{H*3}:flags=neighbor,'
                'pad=1280:960:(ow-iw)/2:(oh-ih)/2:0x2b2b2b,format=yuv420p',
         '-c:v', 'libx264', '-crf', '16', '-preset', 'medium',
         '-c:a', 'aac', '-b:a', '128k', '-ar', '48000',
         '-movflags', '+faststart', '-shortest', out],
        stdin=subprocess.PIPE)
    k = 0
    for n in range(int(total * FPS)):
        t = n / FPS - LEAD
        while k + 1 < len(frames) and frames[k + 1].time <= t:
            k += 1
        p.stdin.write(frames[k].rgb)
    p.stdin.close()
    rc = p.wait()
    if rc:
        raise RuntimeError(f'ffmpeg e\' uscito con codice {rc}')
    return dur, peak
