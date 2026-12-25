# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compressione -lh5- di LHA: copie da una finestra di 8 KB, poi codici di Huffman a blocchi."""

WINDOW, MIN, MAX = 8192, 3, 256     # quanto indietro si copia, e copie di quanti byte
CHAIN = 64                          # posti provati per ogni copia
BLOCK = 16384                       # codici per blocco: al massimo 65535
CODES, POSITIONS, LENGTHS = 510, 14, 19     # quanti simboli hanno i tre alfabeti


def tokens(data):
    """Byte singoli come (byte, None), copie come (lunghezza + 253, distanza - 1)."""
    last, before = {}, [-1] * len(data)
    end, at = len(data), 0

    def learn(i):
        key = data[i:i + MIN]
        if len(key) == MIN:
            before[i] = last.get(key, -1)
            last[key] = i

    def longest(i):
        best, where, limit = MIN - 1, 0, min(MAX, end - i)
        j, tries = last.get(data[i:i + MIN], -1), CHAIN
        while limit > best and j >= 0 and i - j <= WINDOW and tries:
            if data[j + best] == data[i + best]:
                n = 0
                while n < limit and data[j + n] == data[i + n]:
                    n += 1
                if n > best:
                    best, where = n, i - j - 1
                    if n == limit:
                        break
            j, tries = before[j], tries - 1
        return (best, where) if best >= MIN else (0, 0)

    found = longest(0) if end else (0, 0)
    while at < end:
        learn(at)
        length, where = found
        following = longest(at + 1) if at + 1 < end else (0, 0)
        if length and length >= following[0]:       # se la prossima copia e' piu' lunga, aspetta
            yield length + 253, where
            for i in range(at + 1, at + length):
                learn(i)
            at += length
            found = longest(at) if at < end else (0, 0)
        else:
            yield data[at], None
            at, found = at + 1, following


def code_lengths(counts):
    """Lunghezze dei codici di Huffman, al massimo 16 bit."""
    import heapq
    while True:
        heap = [(n, i, (i,)) for i, n in enumerate(counts) if n]
        lengths = [0] * len(counts)
        heapq.heapify(heap)
        while len(heap) > 1:
            a, b = heapq.heappop(heap), heapq.heappop(heap)
            for i in a[2] + b[2]:
                lengths[i] += 1
            heapq.heappush(heap, (a[0] + b[0], a[1], a[2] + b[2]))
        if max(lengths) <= 16:
            return lengths
        counts = [(n + 1) // 2 for n in counts]     # conteggi piu' simili, codici piu' corti


def code_values(lengths):
    values, code = [0] * len(lengths), 0
    for size in range(1, 17):
        for i, n in enumerate(lengths):
            if n == size:
                values[i] = code
                code += 1
        code <<= 1
    return values


class Bits:
    def __init__(self):
        self.out, self.hold, self.n = bytearray(), 0, 0

    def put(self, size, value):
        self.hold, self.n = self.hold << size | value, self.n + size
        while self.n >= 8:
            self.n -= 8
            self.out.append(self.hold >> self.n)
            self.hold &= (1 << self.n) - 1

    def close(self):
        if self.n:
            self.put(8 - self.n, 0)
        return bytes(self.out)


def trimmed(lengths):
    n = len(lengths)
    while n and not lengths[n - 1]:
        n -= 1
    return n


def write_short_table(bits, lengths, size, only, gap):
    """Lunghezze da 3 bit in su. gap: dopo i primi tre, 2 bit dicono quanti zeri seguono."""
    if only is not None:                # un simbolo solo: non serve un codice
        bits.put(size, 0)
        bits.put(size, only)
        return
    n, i = trimmed(lengths), 0
    bits.put(size, n)
    while i < n:
        k = lengths[i]
        i += 1
        if k <= 6:
            bits.put(3, k)
        else:
            bits.put(k - 3, (1 << k - 3) - 2)
        if gap and i == 3:
            while i < 6 and not lengths[i]:
                i += 1
            bits.put(2, i - 3)


def table_steps(lengths):
    """La tabella dei 510 simboli, con le file di zeri accorciate: (simbolo, bit in piu', valore)."""
    i, n = 0, trimmed(lengths)
    while i < n:
        k = lengths[i]
        i += 1
        if k:
            yield k + 2, 0, 0
            continue
        zeros = 1
        while not lengths[i]:           # l'ultimo non e' mai zero
            zeros, i = zeros + 1, i + 1
        if zeros == 19:
            yield 0, 0, 0
            zeros = 18
        if zeros <= 2:
            for _ in range(zeros):
                yield 0, 0, 0
        elif zeros <= 18:
            yield 1, 4, zeros - 3
        else:
            yield 2, 9, zeros - 20


def alphabet(symbols, size):
    counts = [0] * size
    for s in symbols:
        counts[s] += 1
    used = [i for i, n in enumerate(counts) if n]
    if len(used) < 2:
        return [0] * size, [0] * size, used[0] if used else 0
    lengths = code_lengths(counts)
    return lengths, code_values(lengths), None


def pack(data):
    bits, stream, more = Bits(), tokens(data), True
    while more:
        block = []
        for t in stream:
            block.append(t)
            if len(block) == BLOCK:
                break
        else:
            more = False
        if not block:
            break
        clen, cval, conly = alphabet([c for c, _ in block], CODES)
        plen, pval, ponly = alphabet([p.bit_length() for _, p in block if p is not None], POSITIONS)
        bits.put(16, len(block))
        if conly is None:
            steps = list(table_steps(clen))
            tlen, tval, tonly = alphabet([s for s, _, _ in steps], LENGTHS)
            write_short_table(bits, tlen, 5, tonly, True)
            bits.put(9, trimmed(clen))
            for s, extra, value in steps:
                bits.put(tlen[s], tval[s])
                bits.put(extra, value)
        else:
            write_short_table(bits, [], 5, 0, True)
            bits.put(9, 0)
            bits.put(9, conly)
        write_short_table(bits, plen, 4, ponly, False)
        for c, p in block:
            bits.put(clen[c], cval[c])
            if p is not None:
                n = p.bit_length()
                bits.put(plen[n], pval[n])
                if n > 1:
                    bits.put(n - 1, p - (1 << n - 1))
    return bits.close()
