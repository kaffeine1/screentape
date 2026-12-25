# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Dai blocchi audio registrati a una traccia stereo allineata alle immagini.

La ripresa dice quando ogni blocco e' stato *inviato* ad AHI. Un blocco senza link suona
subito; uno con link comincia quando finisce quello a cui e' legato. Una catena di blocchi
legati e' quindi un suono continuo, un `Segment`.

Il suono vero non scorre esattamente alla frequenza dichiarata, e in dieci minuti la
differenza si sente. Pero' un programma puo' riusare una richiesta solo quando il suo blocco
e' finito: ogni riuso da' un limite alla fine vera, e da quelli si ricava la velocita'.
"""
import sys
import wave
from collections import deque
from dataclasses import dataclass, field

import numpy as np

RATE = 48000
CENTER = 0x8000

# tipo AHI: (formato dei campioni, canali, valore massimo)
TYPES = {
    0: ('>i1', 1, 1 << 7), 1: ('>i2', 1, 1 << 15), 8: ('>i4', 1, 1 << 31),
    2: ('>i1', 2, 1 << 7), 3: ('>i2', 2, 1 << 15), 10: ('>i4', 2, 1 << 31),
}
GAP = 0.05          # s: un blocco legato inviato cosi' tardi comincia un suono nuovo
WINDOW = 10.0       # s: sotto questa durata la velocita' non si misura
MAX_DRIFT = 0.02    # una differenza maggiore non e' deriva dell'orologio
SLICE = 10 * RATE   # campioni montati alla volta: un'ora intera non sta in memoria


@dataclass
class Segment:
    start: float
    freq: int
    waits: bool = False     # comincia con un blocco legato a uno che non si conosce
    parts: list = field(default_factory=list)   # (blocco, quanti campioni ne suonano)
    length: int = 0                             # campioni in tutto
    ends: list = field(default_factory=list)    # (campioni alla fine del blocco, riuso)
    speed: float = 1.0                          # campioni veri al secondo / freq
    uses: dict = field(default_factory=dict)    # richiesta: campioni alla fine del suo blocco
    late: deque = field(default_factory=lambda: deque(maxlen=16))   # ultimi ritardi dei riusi

    def offset(self):
        """Quanto il suono vero e' in ritardo, adesso, su quello calcolato."""
        return min(self.late, default=0.0)

    def time_of(self, samples):
        return self.start + samples / (self.freq * self.speed)

    @property
    def end(self):
        return self.time_of(self.length)


def count(block):
    """Campioni in un blocco; None se il tipo e' ignoto."""
    if block.type not in TYPES:
        return None
    fmt, channels, _ = TYPES[block.type]
    return len(block.data) // (np.dtype(fmt).itemsize * channels)


def samples(block):
    """Campioni stereo float di un blocco, con volume e posizione; None se il tipo e' ignoto."""
    if block.type not in TYPES:
        return None
    fmt, channels, full = TYPES[block.type]
    size = np.dtype(fmt).itemsize * channels
    x = np.frombuffer(block.data[:len(block.data) // size * size], fmt)
    x = x.reshape(-1, channels).astype(np.float32) / full
    vol = np.int32(np.uint32(block.volume)) / 65536
    pos = min(block.position, 0x10000) / 65536
    # come AHI, ma col centro a guadagno 1 su entrambi i lati
    return np.repeat(x, 2 // channels, axis=1) * np.float32([2 * vol * (1 - pos), 2 * vol * pos])


def _reuse_times(audio):
    """Per ogni blocco, quando la sua richiesta e' stata inviata di nuovo (o None)."""
    out, nxt = [None] * len(audio), {}
    for i in range(len(audio) - 1, -1, -1):
        b = audio[i]
        if b.request:
            out[i] = nxt.get(b.request)
            nxt[b.request] = b.time
    return out


def segments(audio, quiet=False):
    segs, playing, skipped = [], {}, 0
    for b, reuse in zip(audio, _reuse_times(audio)):
        n = count(b)
        if n is None or not b.freq:
            skipped += 1
            continue
        # BTS1 non dice chi e' la richiesta: il link vale per l'ultimo suono con quel formato
        prev = playing.get(b.link if b.request else (b.type, b.freq)) if b.link else None
        if prev and b.request and prev.uses.get(b.link) != prev.length:
            prev = None         # non segue l'ultimo blocco: in mezzo se n'e' perso uno
        me = b.request or (b.type, b.freq)
        prev_end = prev and prev.end + prev.offset()
        if prev and prev.freq == b.freq and b.time <= prev_end + GAP:
            seg = prev
            if b.request in seg.uses:
                # solo dentro lo stesso suono: dopo una pausa il riuso non dice nulla
                seg.ends.append((seg.uses[b.request], b.time))
                seg.late.append(b.time - seg.time_of(seg.uses[b.request]))
        else:
            # legato a un suono di frequenza diversa: comincia quando quello finisce
            follows = prev and prev_end > b.time
            seg = Segment(prev_end if follows else b.time, b.freq,
                          bool(b.request and b.link and not follows))
            segs.append(seg)
        end = seg.time_of(seg.length + n) + seg.offset()
        if reuse is not None and reuse < end - GAP:
            # richiesta ripresa molto prima della fine: il programma ha interrotto il suono
            n = max(0, min(n, int((reuse - seg.offset() - seg.time_of(seg.length)) * b.freq)))
        seg.parts.append((b, n))
        seg.length += n
        if b.request:
            seg.uses[b.request] = seg.length
        playing[me] = seg
    for s in segs:
        if s.waits:
            _wait_for_the_unknown(s)
        _measure_speed(s)
    if skipped and not quiet:
        print(f'attenzione: {skipped} blocchi audio di tipo sconosciuto ignorati', file=sys.stderr)
    return segs


def _wait_for_the_unknown(seg):
    """Il primo blocco ha aspettato la fine di uno che manca, inviato prima della ripresa o
    perso. Quanto ha aspettato lo dicono i primi riusi, tutti in ritardo di quel tempo."""
    wait = min((t - seg.time_of(n) for n, t in seg.ends[:8]), default=0.0)
    if 0 < wait < seg.length / seg.freq:
        seg.start += wait


def sound_end(audio):
    return max((s.end for s in segments(audio, quiet=True)), default=0.0)


def _measure_speed(seg):
    """Il riuso arriva alla fine del blocco o poco dopo, mai prima: in un gruppo di blocchi il
    ritardo minimo e' quello vero. Se cresce o cala lungo il suono, e' deriva."""
    if not seg.ends or seg.ends[-1][0] / seg.freq < WINDOW:
        return
    n = np.array([e[0] for e in seg.ends]) / seg.freq
    late = np.array([e[1] for e in seg.ends]) - seg.start - n
    quarter = n[-1] / 4
    first, last = n <= n[0] + quarter, n >= n[-1] - quarter
    i, j = np.flatnonzero(first)[late[first].argmin()], np.flatnonzero(last)[late[last].argmin()]
    if n[j] - n[i] < WINDOW / 2:
        return
    drift = (late[j] - late[i]) / (n[j] - n[i])
    if abs(drift) < MAX_DRIFT:
        seg.speed = 1 / (1 + drift)


def _slices(rec, start, end, rate):
    """La traccia stereo float, un pezzo alla volta."""
    total = max(0, round((end - start) * rate))
    segs = [(s, np.cumsum([0] + [n for _, n in s.parts])) for s in segments(rec.audio, quiet=True)
            if s.length]
    for low in range(0, total, SLICE):
        out = np.zeros((min(SLICE, total - low), 2), np.float32)
        for seg, bounds in segs:
            a = max(low, int(np.ceil((seg.start - start) * rate)))
            b = min(low + len(out), int(np.ceil((seg.end - start) * rate)))
            if b <= a:
                continue
            at = (np.arange(a, b) / rate + start - seg.start) * seg.freq * seg.speed
            # solo i blocchi che servono qui, con un campione in piu' per interpolare
            i = max(0, np.searchsorted(bounds, int(at[0]), 'right') - 1)
            j = max(i + 1, np.searchsorted(bounds, int(at[-1]) + 2, 'left'))
            x = np.concatenate([samples(block)[:n] for block, n in seg.parts[i:j]])
            if not len(x):
                continue
            at -= bounds[i]
            for c in 0, 1:
                out[a - low:b - low, c] += np.interp(at, np.arange(len(x)), x[:, c])
        yield out


def pcm(rec, start=0.0, end=None, rate=RATE):
    """Pezzi int16 della traccia stereo tra start ed end (secondi della ripresa)."""
    end = rec.duration if end is None else end
    # piu' programmi insieme possono superare il massimo: un giro per saperlo, uno per scrivere
    peak = max((float(max(x.max(), -x.min())) for x in _slices(rec, start, end, rate)), default=0)
    for x in _slices(rec, start, end, rate):
        yield np.round(x / max(peak, 1) * 32767).astype(np.int16)


def mix(rec, start=0.0, end=None, rate=RATE):
    return np.concatenate([np.zeros((0, 2), np.int16), *pcm(rec, start, end, rate)])


def write_wav(rec, path, start=0.0, end=None):
    with wave.open(path, 'wb') as f:
        f.setnchannels(2)
        f.setsampwidth(2)
        f.setframerate(RATE)
        for x in pcm(rec, start, end):
            f.writeframes(x.astype('<i2').tobytes())
