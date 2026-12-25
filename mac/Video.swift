// ScreenTape - Copyright (C) 2026 Michele Dipace
// SPDX-License-Identifier: GPL-3.0-or-later
// Makes the MP4 with what macOS has built in. Same times and sizes as host/screentape/render.py.
import AVFoundation

private let fps = 25
private let slowest = 0.05      // s between two frames, if the recording does not tell how many it made

struct Video {
    let rec: Recording
    let scale: Int              // a whole number keeps the pixels sharp
    let width, height: Int      // H.264 wants even ones
    let count: Int              // frames

    init(_ rec: Recording) throws {
        guard rec.duration > 0, !rec.updates.isEmpty || rec.frames > 0 else { throw BtsError.noPictures }
        self.rec = rec
        scale = max(1, min(1920 / rec.width, 1080 / rec.height))
        width = align(rec.width * scale, 2)
        height = align(rec.height * scale, 2)
        count = max(1, Int((rec.duration * Double(fps)).rounded(.toNearestOrEven)))
    }

    /// progress gets 0...1, and stops the work by returning false. Nothing is left at url after an
    /// error.
    func write(to url: URL, progress: @escaping (Double) -> Bool) throws {
        do {
            try encode(url, progress)
        } catch {
            try? FileManager.default.removeItem(at: url)
            throw error
        }
    }

    private func encode(_ url: URL, _ progress: (Double) -> Bool) throws {
        func check(_ done: Double) throws {
            if !progress(done) { throw BtsError.cancelled }
        }
        let mixer = try Mixer(rec) { try check(0) }
        let writer = try AVAssetWriter(outputURL: url, fileType: .mp4)
        writer.shouldOptimizeForNetworkUse = true

        let colour = [AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
                      AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
                      AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2]
        let video = AVAssetWriterInput(mediaType: .video, outputSettings: [
            AVVideoCodecKey: AVVideoCodecType.h264, AVVideoWidthKey: width, AVVideoHeightKey: height,
            AVVideoColorPropertiesKey: colour,
            AVVideoCompressionPropertiesKey: [
                AVVideoAverageBitRateKey: max(2_000_000, width * height * 5),
                AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel,
                AVVideoExpectedSourceFrameRateKey: fps, AVVideoMaxKeyFrameIntervalKey: fps * 5
            ] as [String: Any]
        ])
        let pixels = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: video, sourcePixelBufferAttributes: [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey as String: width, kCVPixelBufferHeightKey as String: height
        ])
        let sound = AVAssetWriterInput(mediaType: .audio, outputSettings: [
            AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: soundRate, AVNumberOfChannelsKey: 2,
            AVEncoderBitRateKey: 160_000
        ])
        for input in [video, sound] {
            input.expectsMediaDataInRealTime = false
            guard writer.canAdd(input) else { throw BtsError.writing("AVAssetWriter") }
            writer.add(input)
        }
        func failed() -> BtsError {
            .writing(writer.error?.localizedDescription ?? "AVAssetWriter")
        }
        guard writer.startWriting() else { throw failed() }
        writer.startSession(atSourceTime: .zero)

        // A change happened between the frame before and the one that shows it, on average in the
        // middle; the same goes for the frames of the video. Otherwise the pictures would always be
        // a little late.
        var step = rec.frames > 0 ? rec.duration / Double(rec.frames) : 0
        if !rec.complete { step = min(step, slowest) }
        let early = (step + 1 / Double(fps)) / 2

        let picture = UnsafeMutablePointer<UInt8>.allocate(capacity: rec.width * rec.height * 4)
        defer { picture.deallocate() }
        for i in 0..<rec.width * rec.height * 4 { picture[i] = i % 4 == 3 ? 255 : 0 }

        var next = 0, buffer: CVPixelBuffer?, frame = 0, sample = 0, slice: [Int16] = [], sliceStart = 0
        var soundEnded = false
        do {
            while frame < count || sample < mixer.total {
                guard writer.status == .writing else { throw failed() }
                var worked = false
                if frame < count, video.isReadyForMoreMediaData {
                    try autoreleasepool {
                        var changed = buffer == nil
                        while next < rec.updates.count,
                              rec.updates[next].time <= Double(frame) / Double(fps) + early {
                            try rec.apply(rec.updates[next], to: picture)
                            changed = changed || rec.updates[next].rows > 0
                            next += 1
                        }
                        if changed { buffer = try draw(picture, pixels.pixelBufferPool) }
                        let time = CMTime(value: CMTimeValue(frame), timescale: CMTimeScale(fps))
                        guard pixels.append(buffer!, withPresentationTime: time) else { throw failed() }
                    }
                    frame += 1
                    if frame == count { video.markAsFinished() }
                    worked = true
                    try check(Double(frame) / Double(count))
                }
                if sample < mixer.total, sound.isReadyForMoreMediaData {
                    if sample == sliceStart + slice.count / 2 {
                        sliceStart = sample
                        slice = mixer.pcm(sample)
                    }
                    let from = sample - sliceStart, n = min(8192, slice.count / 2 - from)
                    let block = try samples(slice[from * 2..<(from + n) * 2], at: sample)
                    guard sound.append(block) else { throw failed() }
                    sample += n
                    worked = true
                }
                if sample == mixer.total, !soundEnded {
                    sound.markAsFinished()
                    soundEnded = true
                }
                if !worked {
                    try check(Double(frame) / Double(count))
                    usleep(1000)
                }
            }
        } catch {
            writer.cancelWriting()
            throw error
        }
        writer.endSession(atSourceTime: CMTime(value: CMTimeValue(count), timescale: CMTimeScale(fps)))
        let done = DispatchSemaphore(value: 0)
        writer.finishWriting { done.signal() }
        while done.wait(timeout: .now() + 0.1) == .timedOut {   // it writes a large file once more
            if !progress(1) {
                writer.cancelWriting()
                done.wait()
                throw BtsError.cancelled
            }
        }
        guard writer.status == .completed else { throw failed() }
    }

    /// The picture in a new buffer, enlarged; an odd size gets its last line twice.
    private func draw(_ picture: UnsafePointer<UInt8>, _ pool: CVPixelBufferPool?) throws -> CVPixelBuffer {
        var made: CVPixelBuffer?
        guard let pool, CVPixelBufferPoolCreatePixelBuffer(nil, pool, &made) == kCVReturnSuccess, let made else {
            throw BtsError.writing("CVPixelBuffer")
        }
        for (key, value) in [(kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2),
                             (kCVImageBufferTransferFunctionKey, kCVImageBufferTransferFunction_ITU_R_709_2),
                             (kCVImageBufferYCbCrMatrixKey, kCVImageBufferYCbCrMatrix_ITU_R_709_2)] {
            CVBufferSetAttachment(made, key, value, .shouldPropagate)
        }
        CVPixelBufferLockBaseAddress(made, [])
        defer { CVPixelBufferUnlockBaseAddress(made, []) }
        let base = CVPixelBufferGetBaseAddress(made)!, stride = CVPixelBufferGetBytesPerRow(made)
        picture.withMemoryRebound(to: UInt32.self, capacity: rec.width * rec.height) { source in
            for y in 0..<height {
                let line = base + y * stride, out = line.assumingMemoryBound(to: UInt32.self)
                if y % scale > 0 || y == rec.height * scale {
                    memcpy(line, line - stride, width * 4)
                    continue
                }
                let row = source + y / scale * rec.width
                var at = 0
                for x in 0..<rec.width {
                    for _ in 0..<scale {
                        out[at] = row[x]
                        at += 1
                    }
                }
                if at < width { out[at] = row[rec.width - 1] }
            }
        }
        return made
    }

    private func samples(_ pcm: ArraySlice<Int16>, at start: Int) throws -> CMSampleBuffer {
        var format: CMAudioFormatDescription?, block: CMBlockBuffer?, out: CMSampleBuffer?
        var asbd = AudioStreamBasicDescription(
            mSampleRate: Double(soundRate), mFormatID: kAudioFormatLinearPCM,
            mFormatFlags: kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
            mBytesPerPacket: 4, mFramesPerPacket: 1, mBytesPerFrame: 4, mChannelsPerFrame: 2,
            mBitsPerChannel: 16, mReserved: 0)
        let length = pcm.count * 2
        guard CMAudioFormatDescriptionCreate(allocator: nil, asbd: &asbd, layoutSize: 0, layout: nil,
                                             magicCookieSize: 0, magicCookie: nil, extensions: nil,
                                             formatDescriptionOut: &format) == noErr,
              CMBlockBufferCreateWithMemoryBlock(allocator: nil, memoryBlock: nil, blockLength: length,
                                                 blockAllocator: nil, customBlockSource: nil, offsetToData: 0,
                                                 dataLength: length, flags: kCMBlockBufferAssureMemoryNowFlag,
                                                 blockBufferOut: &block) == noErr,
              pcm.withUnsafeBytes({
                  CMBlockBufferReplaceDataBytes(with: $0.baseAddress!, blockBuffer: block!, offsetIntoDestination: 0,
                                                dataLength: length)
              }) == noErr,
              CMAudioSampleBufferCreateReadyWithPacketDescriptions(
                  allocator: nil, dataBuffer: block!, formatDescription: format!, sampleCount: pcm.count / 2,
                  presentationTimeStamp: CMTime(value: CMTimeValue(start), timescale: CMTimeScale(soundRate)),
                  packetDescriptions: nil, sampleBufferOut: &out) == noErr
        else { throw BtsError.writing("CMSampleBuffer") }
        return out!
    }
}

/// The video goes beside the recording. A file that exists is never replaced: "Say-01 2.mp4".
func freeName(for recording: URL) -> URL {
    // without .dat a dot belongs to the name: "game v1.2"
    let base = recording.pathExtension.lowercased() == "dat" ? recording.deletingPathExtension() : recording
    var url = base.appendingPathExtension("mp4"), n = 2
    while (try? url.checkResourceIsReachable()) == true {
        url = base.deletingLastPathComponent().appendingPathComponent("\(base.lastPathComponent) \(n).mp4")
        n += 1
    }
    return url
}

/// Makes the video of a recording and says where it is. Until it is complete it has no place
/// beside the recording.
func convert(_ rec: Recording, _ recording: URL, progress: @escaping (Double) -> Bool) throws -> URL {
    let files = FileManager.default
    // Better to know now than after the work. A real file, so that macOS asks for its permission now.
    let probe = recording.deletingLastPathComponent().appendingPathComponent(".screentape-\(UUID().uuidString)")
    do {
        try Data().write(to: probe)
        try files.removeItem(at: probe)
    } catch {
        throw BtsError.noAccess(probe.deletingLastPathComponent().lastPathComponent)
    }
    let drawer = try files.url(for: .itemReplacementDirectory, in: .userDomainMask, appropriateFor: recording,
                               create: true)
    defer { try? files.removeItem(at: drawer) }
    let hidden = drawer.appendingPathComponent("video.mp4")
    try Video(rec).write(to: hidden, progress: progress)
    if !progress(1) { throw BtsError.cancelled }
    let out = freeName(for: recording)
    try files.moveItem(at: hidden, to: out)
    return out
}
