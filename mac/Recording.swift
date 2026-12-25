// ScreenTape - Copyright (C) 2026 Michele Dipace
// SPDX-License-Identifier: GPL-3.0-or-later
// Reads BTS1 and BTS2 recordings, see docs/formato.md. The same as host/screentape/parse.py: every
// number of the file is checked, because Swift stops the program on an overflow.
import Foundation

enum BtsError: Error, Equatable {
    case notRecording, damaged, version(Int), noPictures, cancelled
    case writing(String), noAccess(String)
}

struct AudioBlock {
    var time: Double            // seconds since the start of the recording
    var type: Int               // AHI type (1 = 16 bit mono)
    var freq: Int
    var volume: Int             // Fixed 16.16
    var data: Range<Int>        // samples in the file
    var link: Int               // ahir_Link: not 0 if queued after another block
    var position = 0x8000       // Fixed 16.16, 0x8000 = centre
    var request = 0             // address of the request, 0 if unknown (BTS1)
}

struct Update {
    var time: Double
    var rows: Int
    var data: Range<Int>
}

final class Recording {
    let bytes: UnsafePointer<UInt8>
    let size: Int
    private let file: NSData    // keeps bytes alive

    private(set) var version = 1, width = 0, height = 0
    private(set) var audio: [AudioBlock] = []
    private(set) var updates: [Update] = []
    private(set) var complete = true        // false: the recording was cut off
    private(set) var duration = 0.0
    private(set) var frames = 0, lostFrames = 0, lostBlocks = 0

    /// Longer is not a recording but a damaged clock rate: ScreenTape stops after one hour.
    static let longest = 86400.0

    init(_ url: URL) throws {
        file = try NSData(contentsOf: url, options: .mappedIfSafe)
        size = file.length
        bytes = file.bytes.assumingMemoryBound(to: UInt8.self)
        switch size >= 4 ? String(decoding: UnsafeBufferPointer(start: bytes, count: 4), as: UTF8.self) : "" {
        case "BTS1" where size >= 24: try load1()
        case "BTS2" where size >= 32: try load2()
        default: throw BtsError.notRecording
        }
        guard 1..<32768 ~= width, 1..<32768 ~= height, duration <= Recording.longest else {
            throw BtsError.damaged
        }
    }

    func u32(_ i: Int) throws -> Int {
        guard i >= 0, i + 4 <= size else { throw BtsError.damaged }
        return Int(bytes[i]) << 24 | Int(bytes[i + 1]) << 16 | Int(bytes[i + 2]) << 8 | Int(bytes[i + 3])
    }

    private func u16(_ i: Int) -> Int {
        Int(bytes[i]) << 8 | Int(bytes[i + 1])
    }

    private func part(_ i: Int, _ length: Int) throws -> Range<Int> {
        guard length >= 0, i + length <= size else { throw BtsError.damaged }
        return i..<i + length
    }

    private func clock(_ i: Int) throws -> Double {
        let rate = try u32(i)
        guard rate > 0 else { throw BtsError.damaged }
        return Double(rate)
    }

    private func load1() throws {
        width = try u32(4)
        height = try u32(8)
        guard width < 32768, height < 32768 else { throw BtsError.damaged }
        let rate = try clock(12)
        var i = 24, end = 24 + (try u32(16))
        while i < end {
            let length = try u32(i + 16)
            audio.append(AudioBlock(time: Double(try u32(i)) / rate, type: try u32(i + 4), freq: try u32(i + 8),
                                    volume: try u32(i + 12), data: try part(i + 24, length), link: try u32(i + 20)))
            i += 24 + align(length, 4)
        }
        end += try u32(20)
        while i < end {
            let rows = try u32(i + 4)
            let length = rows * (4 + align(width * 3, 4))
            updates.append(Update(time: Double(try u32(i)) / rate, rows: rows, data: try part(i + 8, length)))
            i += 8 + length
        }
        frames = updates.count
        duration = lastTime()
    }

    private func load2() throws {
        version = 2
        complete = false
        guard try u32(4) == 2 else { throw BtsError.version(try u32(4)) }
        width = try u32(8)
        height = try u32(12)
        let rate = try clock(16)
        var i = 32
        while i + 8 <= size {
            let kind = try u32(i), length = try u32(i + 4)
            i += 8
            if i + length > size { break }      // cut off: what is before is good
            switch kind {
            case 0x41554449:                    // AUDI
                guard length >= 32 else { throw BtsError.damaged }
                audio.append(AudioBlock(time: Double(try u32(i)) / rate, type: try u32(i + 4), freq: try u32(i + 8),
                                        volume: try u32(i + 12), data: i + 32..<i + length, link: try u32(i + 20),
                                        position: try u32(i + 16), request: try u32(i + 24)))
            case 0x56494445:                    // VIDE
                guard length >= 8 else { throw BtsError.damaged }
                updates.append(Update(time: Double(try u32(i)) / rate, rows: try u32(i + 4), data: i + 8..<i + length))
            case 0x444F4E45:                    // DONE
                guard length >= 20 else { throw BtsError.damaged }
                duration = Double(try u32(i)) / rate
                frames = try u32(i + 4)
                lostFrames = try u32(i + 8)
                lostBlocks = try u32(i + 16)
                complete = true
            default: break                      // from a later version
            }
            i += align(length, 8)
        }
        if !complete {
            frames = updates.count
            duration = lastTime()
        }
    }

    /// Without DONE: the last picture or the end of the last sound.
    private func lastTime() -> Double {
        max(updates.last?.time ?? 0, segments(audio).map(\.end).max() ?? 0)
    }

    /// Draws the changes into a picture of width * height pixels, four bytes each: B, G, R, 255.
    func apply(_ u: Update, to picture: UnsafeMutablePointer<UInt8>) throws {
        var i = u.data.lowerBound
        let end = u.data.upperBound

        for _ in 0..<u.rows {
            var x = 0, w = width, packed = 0, y: Int
            if version == 1 {
                y = try u32(i)
                i += 4
            } else {
                guard i + 8 <= end else { throw BtsError.damaged }
                (y, x, w, packed) = (u16(i), u16(i + 2), u16(i + 4), u16(i + 6))
                i += 8
            }
            let length = packed > 0 ? packed : w * 3
            guard i + length <= end, y < height, x + w <= width else { throw BtsError.damaged }
            let out = picture + (y * width + x) * 4
            if packed > 0 {
                try unpack(i..<i + length, w, out)
            } else {
                for n in 0..<w { pixel(i + n * 3, out + n * 4) }
            }
            i += align(length, 4)
        }
    }

    @inline(__always) private func pixel(_ i: Int, _ out: UnsafeMutablePointer<UInt8>) {
        out[0] = bytes[i + 2]
        out[1] = bytes[i + 1]
        out[2] = bytes[i]
        out[3] = 255
    }

    /// Part of a row, see pack() in common/bts2.c.
    private func unpack(_ range: Range<Int>, _ width: Int, _ out: UnsafeMutablePointer<UInt8>) throws {
        var i = range.lowerBound, n = 0

        while i < range.upperBound {
            let c = Int(bytes[i])
            let different = c < 128 ? c + 1 : 1, count = c < 128 ? c + 1 : c - 126
            guard i + 1 + different * 3 <= range.upperBound, n + count <= width else { throw BtsError.damaged }
            for k in 0..<count { pixel(i + 1 + (different > 1 ? k * 3 : 0), out + (n + k) * 4) }
            i += 1 + different * 3
            n += count
        }
        guard n == width else { throw BtsError.damaged }
    }
}

func align(_ n: Int, _ a: Int) -> Int {
    (n + a - 1) / a * a
}
