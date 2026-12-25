// ScreenTape - Copyright (C) 2026 Michele Dipace
// SPDX-License-Identifier: GPL-3.0-or-later
// From the recorded sound blocks to a stereo track that fits the pictures. This is
// host/screentape/mix.py step by step, where the reasons are explained; tests/test_mac.py checks that
// both give the same samples.
import Foundation

let soundRate = 48000
private let gap = 0.05, window = 10.0, maxDrift = 0.02

/// Bytes of a sample and channels of an AHI type.
private func layout(_ type: Int) -> (bytes: Int, channels: Int)? {
    switch type {
    case 0: return (1, 1)
    case 1: return (2, 1)
    case 8: return (4, 1)
    case 2: return (1, 2)
    case 3: return (2, 2)
    case 10: return (4, 2)
    default: return nil
    }
}

final class Segment {
    var start: Double
    let freq: Int
    let waits: Bool             // starts with a block linked to one we do not know
    var parts: [(block: AudioBlock, count: Int)] = []
    var length = 0              // samples in all
    var ends: [(samples: Int, time: Double)] = []       // end of a block, and when its request came again
    var speed = 1.0             // true samples a second / freq
    var uses: [Int: Int] = [:]
    var late: [Double] = []     // of the last 16 reuses

    init(_ start: Double, _ freq: Int, _ waits: Bool) {
        self.start = start
        self.freq = freq
        self.waits = waits
    }

    var offset: Double { late.min() ?? 0 }
    var end: Double { time(length) }

    func time(_ samples: Int) -> Double {
        start + Double(samples) / (Double(freq) * speed)
    }

    /// The first block waited for one that is missing. The first reuses are all late by that time.
    fileprivate func waitForTheUnknown() {
        let wait = ends.prefix(8).map { $0.time - time($0.samples) }.min() ?? 0
        if wait > 0, wait < Double(length) / Double(freq) { start += wait }
    }

    /// A request comes back when its block has ended or a little later: the smallest delay is the
    /// true one, and if it grows along the sound that is drift.
    fileprivate func measureSpeed() {
        guard let last = ends.last, Double(last.samples) / Double(freq) >= window else { return }
        let n = ends.map { Double($0.samples) / Double(freq) }
        let late = zip(ends, n).map { $0.time - start - $1 }
        let quarter = n[n.count - 1] / 4
        func smallest(_ wanted: (Double) -> Bool) -> Int {
            n.indices.filter { wanted(n[$0]) }.min { late[$0] < late[$1] }!
        }
        let i = smallest { $0 <= n[0] + quarter }, j = smallest { $0 >= n[n.count - 1] - quarter }
        guard n[j] - n[i] >= window / 2 else { return }
        let drift = (late[j] - late[i]) / (n[j] - n[i])
        if abs(drift) < maxDrift { speed = 1 / (1 + drift) }
    }
}

/// Which sound follows which: by request, or by format in BTS1.
private struct Player: Hashable {
    var request = 0, type = 0, freq = 0
}

func segments(_ audio: [AudioBlock]) -> [Segment] {
    var reuse = [Double?](repeating: nil, count: audio.count), next: [Int: Double] = [:]
    for i in audio.indices.reversed() where audio[i].request != 0 {
        reuse[i] = next[audio[i].request]
        next[audio[i].request] = audio[i].time
    }

    var segs: [Segment] = [], playing: [Player: Segment] = [:]
    for (b, reuse) in zip(audio, reuse) {
        guard let (bytes, channels) = layout(b.type), b.freq > 0 else { continue }
        var n = b.data.count / (bytes * channels)
        let format = Player(type: b.type, freq: b.freq)
        var prev = b.link == 0 ? nil : playing[b.request != 0 ? Player(request: b.link) : format]
        if let p = prev, b.request != 0, p.uses[b.link] != p.length {
            prev = nil          // does not follow the last block: one in between was lost
        }
        let prevEnd = prev.map { $0.end + $0.offset } ?? 0
        let seg: Segment
        if let p = prev, p.freq == b.freq, b.time <= prevEnd + gap {
            seg = p
            if let used = seg.uses[b.request] {
                seg.ends.append((used, b.time))
                seg.late.append(b.time - seg.time(used))
                if seg.late.count > 16 { seg.late.removeFirst() }
            }
        } else {
            let follows = prev != nil && prevEnd > b.time
            seg = Segment(follows ? prevEnd : b.time, b.freq, b.request != 0 && b.link != 0 && !follows)
            segs.append(seg)
        }
        if let reuse, reuse < seg.time(seg.length + n) + seg.offset - gap {
            // taken back long before the end: the program stopped the sound
            let left = (reuse - seg.offset - seg.time(seg.length)) * Double(b.freq)
            n = left <= 0 ? 0 : left < Double(n) ? Int(left) : n
        }
        seg.parts.append((b, n))
        seg.length += n
        if b.request != 0 { seg.uses[b.request] = seg.length }
        playing[b.request != 0 ? Player(request: b.request) : format] = seg
    }
    for s in segs {
        if s.waits { s.waitForTheUnknown() }
        s.measureSpeed()
    }
    return segs
}

/// The whole track in pieces of ten seconds.
final class Mixer {
    static let slice = 10 * soundRate
    let total: Int
    private let rec: Recording
    private let segs: [(seg: Segment, bounds: [Int])]
    private var peak = 1.0

    init(_ rec: Recording, check: () throws -> Void = {}) throws {
        self.rec = rec
        total = Int((rec.duration * Double(soundRate)).rounded(.toNearestOrEven))
        segs = segments(rec.audio).filter { $0.length > 0 }.map { s in
            (s, s.parts.reduce(into: [0]) { $0.append($0[$0.count - 1] + $1.count) })
        }
        // several programs together can be too loud: once to find out, once to write
        for low in stride(from: 0, to: total, by: Mixer.slice) {
            try check()
            for v in floats(low) { peak = max(peak, Double(abs(v))) }
        }
    }

    /// Stereo samples from low on, at most a slice.
    func pcm(_ low: Int) -> [Int16] {
        floats(low).map { Int16(($0 / Float(peak) * 32767).rounded(.toNearestOrEven)) }
    }

    private func floats(_ low: Int) -> [Float] {
        let count = min(Mixer.slice, total - low), rate = Double(soundRate)
        var out = [Float](repeating: 0, count: count * 2)

        for (seg, bounds) in segs {
            let a = max(Double(low), (seg.start * rate).rounded(.up))
            let b = min(Double(low + count), (seg.end * rate).rounded(.up))
            guard b > a else { continue }
            let first = Int(a), last = Int(b) - 1
            let position = { (n: Int) in (Double(n) / rate - seg.start) * Double(seg.freq) * seg.speed }
            // only the blocks needed here, with one sample more for the interpolation
            let i = max(0, firstIndex(bounds) { $0 > Int(position(first)) } - 1)
            let j = min(seg.parts.count, max(i + 1, firstIndex(bounds) { $0 >= Int(position(last)) + 2 }))
            guard i < j else { continue }
            var x: [Float] = []
            for (block, n) in seg.parts[i..<j] { append(block, n, to: &x) }
            let samples = x.count / 2
            if samples == 0 { continue }
            x.withUnsafeBufferPointer { x in
                out.withUnsafeMutableBufferPointer { out in
                    for n in first...last {
                        let at = min(max(position(n) - Double(bounds[i]), 0), Double(samples - 1))
                        let k = Int(at), more = min(k + 1, samples - 1), part = at - Double(k)
                        for c in 0...1 {
                            let v = Double(x[k * 2 + c]), w = Double(x[more * 2 + c])
                            out[(n - low) * 2 + c] = Float(Double(out[(n - low) * 2 + c]) + (w - v) * part + v)
                        }
                    }
                }
            }
        }
        return out
    }

    /// The first n samples of a block as stereo, with volume and position.
    private func append(_ b: AudioBlock, _ n: Int, to out: inout [Float]) {
        let (bytes, channels) = layout(b.type)!, full = Float(1 << (bytes * 8 - 1))
        let vol = Double(Int32(truncatingIfNeeded: b.volume)) / 65536, pos = Double(min(b.position, 0x10000)) / 65536
        let gain = [Float(2 * vol * (1 - pos)), Float(2 * vol * pos)]
        out.reserveCapacity(out.count + n * 2)
        for s in 0..<n {
            for c in 0...1 {
                let i = b.data.lowerBound + (s * channels + c * (channels - 1)) * bytes
                var v = Int32(Int8(bitPattern: rec.bytes[i]))
                for k in 1..<max(bytes, 1) where bytes > 1 { v = v << 8 | Int32(rec.bytes[i + k]) }
                out.append(Float(v) / full * gain[c])
            }
        }
    }
}

/// In a sorted list; its length if there is none.
private func firstIndex(_ list: [Int], _ wanted: (Int) -> Bool) -> Int {
    var low = 0, high = list.count
    while low < high {
        let mid = (low + high) / 2
        if wanted(list[mid]) { high = mid } else { low = mid + 1 }
    }
    return low
}
