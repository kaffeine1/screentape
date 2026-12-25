// ScreenTape - Copyright (C) 2026 Michele Dipace
// SPDX-License-Identifier: GPL-3.0-or-later
// The window: drop recordings, get videos.
import AppKit
import SwiftUI
import UniformTypeIdentifiers

/// One recording in the list. Only the main thread changes it.
final class Job: ObservableObject, Identifiable {
    enum State {
        case waiting, working(Double), done(URL), failed(String)
    }
    let source: URL
    @Published var state = State.waiting
    @Published var facts = ""
    @Published var notes: [String] = []
    let stop = Flag()

    init(_ source: URL) { self.source = source }

    var isFinished: Bool {
        switch state {
        case .waiting, .working: return false
        case .done, .failed: return true
        }
    }
}

/// Set by the window, read by the thread that works.
final class Flag {
    private let lock = NSLock()
    private var value = false

    func raise() { lock.withLock { value = true } }
    var isUp: Bool { lock.withLock { value } }
}

final class Jobs: ObservableObject {
    static let shared = Jobs()
    @Published private(set) var list: [Job] = []
    @Published var isOver = false       // a file is held over the window; @State would need Xcode
    var showWindow: () -> Void = {}
    private let queue = DispatchQueue(label: "video", qos: .userInitiated)

    var isBusy: Bool { list.contains { !$0.isFinished } }

    func add(_ urls: [URL]) {
        for url in urls where !list.contains(where: { $0.source == url && !$0.isFinished }) {
            let job = Job(url)
            list.append(job)
            queue.async { self.work(job) }
        }
    }

    func remove(_ job: Job) {
        job.stop.raise()
        list.removeAll { $0 === job }
    }

    /// Before the program ends: waits until the unfinished file is gone, also of a job that was
    /// taken off the list. The work never waits for the main thread.
    func stopAll() {
        list.forEach { $0.stop.raise() }
        let done = DispatchSemaphore(value: 0)
        queue.async { done.signal() }
        _ = done.wait(timeout: .now() + 5)
    }

    private func work(_ job: Job) {
        let awake = ProcessInfo.processInfo.beginActivity(options: .userInitiated, reason: "video")
        defer { ProcessInfo.processInfo.endActivity(awake) }
        func show(_ state: Job.State) { DispatchQueue.main.async { job.state = state } }

        if job.stop.isUp { return show(.failed(describe(BtsError.cancelled))) }
        show(.working(0))
        do {
            let rec = try Recording(job.source)
            DispatchQueue.main.async {
                job.facts = facts(rec)
                job.notes = warnings(rec)
            }
            var shown = 0.0
            show(.done(try convert(rec, job.source) { done in
                if done - shown >= 0.01 {
                    shown = done
                    show(.working(done))
                }
                return !job.stop.isUp
            }))
        } catch {
            show(.failed(describe(error)))
        }
    }
}

struct JobRow: View {
    @ObservedObject var job: Job

    var body: some View {
        HStack(alignment: .top, spacing: 10) {
            symbol.font(.title2).frame(width: 26)
            VStack(alignment: .leading, spacing: 4) {
                Text(job.source.lastPathComponent).fontWeight(.medium).lineLimit(1).truncationMode(.middle)
                switch job.state {
                case .waiting:
                    small(say("Waiting", "In attesa"))
                case .working(let done):
                    ProgressView(value: done)
                case .done(let url):
                    small(job.facts)
                    ForEach(job.notes, id: \.self) { small($0).foregroundColor(.orange) }
                    HStack {
                        Button(say("Play", "Guarda")) { NSWorkspace.shared.open(url) }
                        Button(say("Show in Finder", "Mostra nel Finder")) {
                            NSWorkspace.shared.activateFileViewerSelecting([url])
                        }
                        small(url.lastPathComponent)
                    }
                case .failed(let why):
                    small(why).foregroundColor(.red)
                }
            }
            Spacer(minLength: 0)
            Button { Jobs.shared.remove(job) } label: { Image(systemName: "xmark.circle.fill") }
                .buttonStyle(.plain).foregroundColor(.secondary)
                .help(job.isFinished ? say("Take it off the list", "Togli dall'elenco") : say("Stop", "Interrompi"))
                .accessibilityLabel(job.isFinished ? say("Take it off the list", "Togli dall'elenco")
                                                   : say("Stop", "Interrompi"))
        }
        .padding(.vertical, 6)
    }

    private func small(_ s: String) -> Text { Text(s).font(.callout) }

    private var symbol: some View {
        switch job.state {
        case .waiting: return Image(systemName: "clock").foregroundColor(.secondary)
        case .working: return Image(systemName: "film").foregroundColor(.accentColor)
        case .done: return Image(systemName: "checkmark.circle.fill").foregroundColor(.green)
        case .failed: return Image(systemName: "exclamationmark.triangle.fill").foregroundColor(.red)
        }
    }
}

struct ContentView: View {
    @ObservedObject private var jobs = Jobs.shared
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        VStack(spacing: 14) {
            dropZone
            if !jobs.list.isEmpty {
                ScrollView {
                    VStack(spacing: 0) {
                        ForEach(jobs.list.reversed()) { job in
                            JobRow(job: job)
                            Divider()
                        }
                    }
                }
            }
        }
        .padding(18)
        .frame(minWidth: 460, minHeight: 320)
        .contentShape(Rectangle())
        .onAppear { jobs.showWindow = { openWindow(id: "main") } }
        .dropDestination(for: URL.self) { urls, _ in
            jobs.add(urls.filter(\.isFileURL))
            return true
        } isTargeted: { jobs.isOver = $0 }
    }

    private var dropZone: some View {
        VStack(spacing: 8) {
            Image(systemName: "film.stack").font(.system(size: 38)).foregroundColor(.accentColor)
            Text(say("Drop your recordings here", "Trascina qui le riprese")).font(.title3)
            Text(say("The MP4 video goes beside the .dat file of the Amiga.",
                     "Il video MP4 va accanto al file .dat dell'Amiga."))
                .font(.callout).foregroundColor(.secondary).multilineTextAlignment(.center)
            Button(say("Choose...", "Scegli...")) { chooseFiles() }
        }
        .frame(maxWidth: .infinity, maxHeight: jobs.list.isEmpty ? .infinity : 150)
        .padding(.vertical, 10)
        .background(RoundedRectangle(cornerRadius: 12).fill(Color.accentColor.opacity(jobs.isOver ? 0.15 : 0.04)))
        .overlay(RoundedRectangle(cornerRadius: 12)
            .strokeBorder(jobs.isOver ? Color.accentColor : Color.secondary.opacity(0.5),
                          style: StrokeStyle(lineWidth: 2, dash: [7, 5])))
    }
}

func chooseFiles() {
    let panel = NSOpenPanel()
    panel.allowsMultipleSelection = true
    panel.message = say("Recordings made with ScreenTape", "Riprese fatte con ScreenTape")
    if panel.runModal() == .OK { Jobs.shared.add(panel.urls) }
}

final class Delegate: NSObject, NSApplicationDelegate {
    /// Dropped on the icon, or "Open with".
    func application(_ application: NSApplication, open urls: [URL]) { Jobs.shared.add(urls) }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard Jobs.shared.isBusy else {
            Jobs.shared.stopAll()
            return .terminateNow
        }
        let alert = NSAlert()
        alert.messageText = say("A video is not finished yet.", "Un video non è ancora finito.")
        alert.informativeText = say("If you quit now it is not made. The recording stays as it is.",
                                    "Se esci adesso non viene creato. La ripresa resta com'è.")
        alert.addButton(withTitle: say("Go on", "Continua"))
        alert.addButton(withTitle: say("Quit", "Esci"))
        guard alert.runModal() == .alertSecondButtonReturn else {
            Jobs.shared.showWindow()    // closing it is what may have brought us here
            return .terminateCancel
        }
        Jobs.shared.stopAll()
        return .terminateNow
    }
}

struct VideoApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) private var delegate

    var body: some Scene {
        Window("ScreenTape Video", id: "main") { ContentView() }
            .defaultSize(width: 520, height: 420)
            .commands {
                CommandGroup(after: .newItem) {
                    Button(say("Open...", "Apri...")) { chooseFiles() }.keyboardShortcut("o")
                }
            }
    }
}
