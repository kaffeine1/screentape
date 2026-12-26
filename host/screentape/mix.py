# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""From the recorded audio blocks to a stereo track aligned with the pictures.

The recording says when each block was *sent* to AHI. A block without a link plays at once;
one with a link starts when the block it is linked to ends. A chain of linked blocks is
therefore one continuous sound, a `Segment`.

The real sound does not run exactly at the declared frequency, and over ten minutes the
difference can be heard. But a program can reuse a request only when its block has ended:
each reuse gives a limit for the real end, and the speed is worked out from those.
"""
import sys
import wave
from collections import deque
from dataclasses import dataclass, field

import numpy as np

RATE = 48000
CENTER = 0x8000

# AHI type: (sample format, channels, maximum value)
TYPES = {
    0: ('>i1', 1, 1 << 7), 1: ('>i2', 1, 1 << 15), 8: ('>i4', 1, 1 << 31),
    2: ('>i1', 2, 1 << 7), 3: ('>i2', 2, 1 << 15), 10: ('>i4', 2, 1 << 31),
}
GAP = 0.05          # s: a linked block sent this late starts a new sound
WINDOW = 10.0       # s: below this length the speed is not measured
MAX_DRIFT = 0.02    # a larger difference is not clock drift
SLICE = 10 * RATE   # samples mixed at a time: a whole hour does not fit in memory


@dataclass
class Segment:
    start: float
    freq: int
    waits: bool = False     # starts with a block linked to one that is not known
    parts: list = field(default_factory=list)   # (block, how many of its samples play)
    length: int = 0                             # samples in all
    ends: list = field(default_factory=list)    # (samples at the end of the block, reuse)
    speed: float = 1.0                          # real samples per second / freq
    uses: dict = field(default_factory=dict)    # request: samples at the end of its block
    late: deque = field(default_factory=lambda: deque(maxlen=16))   # latest delays of the reuses

    def offset(self):
        """How late the real sound is, right now, compared with the calculated one."""
        return min(self.late, default=0.0)

    def time_of(self, samples):
        return self.start + samples / (self.freq * self.speed)

    @property
    def end(self):
        return self.time_of(self.length)


def count(block):
    """Samples in a block; None if the type is unknown."""
    if block.type not in TYPES:
        return None
    fmt, channels, _ = TYPES[block.type]
    return len(block.data) // (np.dtype(fmt).itemsize * channels)


def samples(block):
    """Stereo float samples of a block, with volume and position; None if the type is unknown."""
    if block.type not in TYPES:
        return None
    fmt, channels, full = TYPES[block.type]
    size = np.dtype(fmt).itemsize * channels
    x = np.frombuffer(block.data[:len(block.data) // size * size], fmt)
    x = x.reshape(-1, channels).astype(np.float32) / full
    vol = np.int32(np.uint32(block.volume)) / 65536
    pos = min(block.position, 0x10000) / 65536
    # like AHI, but with the centre at gain 1 on both sides
    return np.repeat(x, 2 // channels, axis=1) * np.float32([2 * vol * (1 - pos), 2 * vol * pos])


def _reuse_times(audio):
    """For each block, when its request was sent again (or None)."""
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
        # BTS1 does not say which request it is: the link means the last sound with that format
        prev = playing.get(b.link if b.request else (b.type, b.freq)) if b.link else None
        if prev and b.request and prev.uses.get(b.link) != prev.length:
            prev = None         # does not follow the last block: one in between was lost
        me = b.request or (b.type, b.freq)
        prev_end = prev and prev.end + prev.offset()
        if prev and prev.freq == b.freq and b.time <= prev_end + GAP:
            seg = prev
            if b.request in seg.uses:
                # only within the same sound: after a pause the reuse says nothing
                seg.ends.append((seg.uses[b.request], b.time))
                seg.late.append(b.time - seg.time_of(seg.uses[b.request]))
        else:
            # linked to a sound of a different frequency: starts when that one ends
            follows = prev and prev_end > b.time
            seg = Segment(prev_end if follows else b.time, b.freq,
                          bool(b.request and b.link and not follows))
            segs.append(seg)
        end = seg.time_of(seg.length + n) + seg.offset()
        if reuse is not None and reuse < end - GAP:
            # request taken back long before the end: the program has cut the sound off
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
        print(f'warning: {skipped} audio blocks of an unknown type left out', file=sys.stderr)
    return segs


def _wait_for_the_unknown(seg):
    """The first block waited for the end of one that is missing, sent before the recording or
    lost. The first reuses tell how long it waited: they are all late by that time."""
    wait = min((t - seg.time_of(n) for n, t in seg.ends[:8]), default=0.0)
    if 0 < wait < seg.length / seg.freq:
        seg.start += wait


def sound_end(audio):
    return max((s.end for s in segments(audio, quiet=True)), default=0.0)


def _measure_speed(seg):
    """The reuse comes at the end of the block or shortly after, never before: in a group of
    blocks the smallest delay is the real one. If it grows or shrinks along the sound, it is
    drift."""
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
    """The stereo float track, one piece at a time."""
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
            # only the blocks needed here, with one more sample to interpolate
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
    """int16 pieces of the stereo track between start and end (seconds of the recording)."""
    end = rec.duration if end is None else end
    # several programs together can exceed the maximum: one pass to find out, one to write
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
