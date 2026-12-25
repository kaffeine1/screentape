// ScreenTape - Copyright (C) 2026 Michele Dipace
// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation

/// The words of the user's language: Italian, or English for everybody else.
func say(_ english: String, _ italian: String) -> String {
    isItalian ? italian : english
}

private let isItalian = Bundle.main.preferredLocalizations.first?.hasPrefix("it") ?? false

func describe(_ error: Error) -> String {
    switch error as? BtsError {
    case .notRecording: return say("This is not a ScreenTape recording.", "Non è una ripresa di ScreenTape.")
    case .damaged: return say("The recording is damaged.", "La ripresa è danneggiata.")
    case .version(let n):
        return say("This recording was made by a later ScreenTape (format \(n)).",
                   "Questa ripresa è di un ScreenTape più recente (formato \(n)).")
    case .noPictures: return say("There are no pictures in this recording.", "In questa ripresa non ci sono immagini.")
    case .cancelled: return say("Stopped.", "Interrotto.")
    case .writing(let why): return say("The video cannot be written: \(why)", "Non riesco a scrivere il video: \(why)")
    case .noAccess(let folder):
        return say("The folder \"\(folder)\" cannot be written to. Copy the recording somewhere else.",
                   "Nella cartella \"\(folder)\" non si può scrivere. Copia la ripresa da un'altra parte.")
    case nil: return error.localizedDescription
    }
}

/// What the user should know about a recording that could be read.
func warnings(_ rec: Recording) -> [String] {
    var out: [String] = []
    if !rec.complete {
        out.append(say("The recording was cut off: the video ends where the file ends.",
                       "La ripresa si è interrotta: il video finisce dove finisce il file."))
    }
    if rec.lostFrames > 0 {
        out.append(say("Frames lost on the Amiga, because its disk was too slow: \(rec.lostFrames).",
                       "Immagini perse sull'Amiga, perché il disco era troppo lento: \(rec.lostFrames)."))
    }
    if rec.lostBlocks > 0 {
        out.append(say("Pieces of sound lost on the Amiga: \(rec.lostBlocks).",
                       "Parti di audio perse sull'Amiga: \(rec.lostBlocks)."))
    }
    return out
}

func facts(_ rec: Recording) -> String {
    let s = Int(rec.duration.rounded())
    let length = s < 60 ? "\(s) s" : "\(s / 60) min \(s % 60) s"
    return "\(length), \(rec.width) x \(rec.height), "
        + (rec.audio.isEmpty ? say("no sound", "nessun suono") : say("with sound", "con l'audio"))
}
