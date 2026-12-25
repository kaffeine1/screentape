// ScreenTape - Copyright (C) 2026 Michele Dipace
// SPDX-License-Identifier: GPL-3.0-or-later
// With arguments it works without a window, for tests/test_mac.py:
//   --video RECORDING OUT.mp4   --pcm RECORDING OUT   --rgb RECORDING OUT
//   --beside RECORDING STOP     like the window; stops when STOP (0...1) is done, 2: never
import Foundation

func run(_ what: String, _ recording: String, _ out: String) throws {
    let rec = try Recording(URL(fileURLWithPath: recording)), url = URL(fileURLWithPath: out)

    switch what {
    case "--video":
        try Video(rec).write(to: url) { _ in true }
    case "--beside":
        let stop = Double(out) ?? 2
        print(try convert(rec, URL(fileURLWithPath: recording)) { $0 < stop }.lastPathComponent)
    case "--pcm":
        let mixer = try Mixer(rec)
        var data = Data()
        for low in stride(from: 0, to: mixer.total, by: Mixer.slice) {
            mixer.pcm(low).withUnsafeBytes { data.append(contentsOf: $0) }
        }
        try data.write(to: url)
    default:
        let size = rec.width * rec.height * 4
        let picture = UnsafeMutablePointer<UInt8>.allocate(capacity: size)
        defer { picture.deallocate() }
        picture.initialize(repeating: 0, count: size)
        var data = Data()
        for u in rec.updates {
            try rec.apply(u, to: picture)
            for i in stride(from: 0, to: size, by: 4) {
                data.append(contentsOf: [picture[i + 2], picture[i + 1], picture[i]])
            }
        }
        try data.write(to: url)
    }
}

let arguments = CommandLine.arguments
if arguments.count == 4, ["--video", "--beside", "--pcm", "--rgb"].contains(arguments[1]) {
    do {
        try run(arguments[1], arguments[2], arguments[3])
    } catch {
        FileHandle.standardError.write(Data("screentape: \(describe(error))\n".utf8))
        exit(1)
    }
} else {
    VideoApp.main()
}
