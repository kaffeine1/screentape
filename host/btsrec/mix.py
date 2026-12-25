# btsrec - Copyright (C) 2026 Michele Dipace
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


@dataclass
class Segment:
    start: float
    freq: int
    parts: list = field(default_factory=list)   # campioni stereo dei blocchi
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


def segments(audio):
    segs, playing, skipped = [], {}, 0
    for b, reuse in zip(audio, _reuse_times(audio)):
        x = samples(b)
        if x is None or not b.freq:
            skipped += 1
            continue
        # BTS1 non dice chi e' la richiesta: il link vale per l'ultimo suono con quel formato
        prev = playing.get(b.link if b.request else (b.type, b.freq)) if b.link else None
        me = b.request or (b.type, b.freq)
        if prev and b.request in prev.uses:
            prev.late.append(b.time - prev.time_of(prev.uses[b.request]))
        if prev and prev.freq == b.freq and b.time <= prev.end + prev.offset() + GAP:
            seg = prev
        else:
            # legato a un suono di frequenza diversa: comincia quando quello finisce
            seg = Segment(max(b.time, prev.end + prev.offset()) if prev else b.time, b.freq)
            segs.append(seg)
        end = seg.time_of(seg.length + len(x))
        if reuse is not None and reuse < end + seg.offset() - GAP:
            # richiesta ripresa molto prima della fine: il programma ha interrotto il suono
            keep = int((reuse - seg.offset() - seg.time_of(seg.length)) * b.freq)
            x, reuse = x[:max(0, keep)], None
        seg.parts.append(x)
        seg.length += len(x)
        if reuse is not None:
            seg.ends.append((seg.length, reuse))
        if b.request:
            seg.uses[b.request] = seg.length
        playing[me] = seg
    for s in segs:
        _measure_speed(s)
    if skipped:
        print(f'attenzione: {skipped} blocchi audio di tipo sconosciuto ignorati', file=sys.stderr)
    return segs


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


def mix(rec, start=0.0, end=None, rate=RATE):
    """Traccia stereo int16 tra start ed end (secondi della ripresa)."""
    end = rec.duration if end is None else end
    out = np.zeros((max(0, round((end - start) * rate)), 2), np.float32)
    for seg in segments(rec.audio):
        a = max(0, int(np.ceil((seg.start - start) * rate)))
        b = min(len(out), int(np.ceil((seg.end - start) * rate)))
        if b <= a or not seg.length:
            continue
        x = np.concatenate(seg.parts)
        at = (np.arange(a, b) / rate + start - seg.start) * seg.freq * seg.speed
        for c in 0, 1:
            out[a:b, c] += np.interp(at, np.arange(len(x)), x[:, c]).astype(np.float32)
    peak = float(np.abs(out).max(initial=0))
    if peak > 1:            # piu' programmi insieme possono superare il massimo
        out /= peak
    return np.round(out * 32767).astype(np.int16)
