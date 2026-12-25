// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI
import UIKit

/// Makes an MP4 of a recording and hands it to the share sheet.
@MainActor final class Mp4Export: ObservableObject {
    struct Made: Identifiable {
        let url: URL
        var id: URL { url }
    }

    @Published private(set) var progress: Double?
    @Published private(set) var title = ""
    @Published var file: Made?
    @Published var problem: String?
    private var task: Task<Void, Never>?

    private static let folder = FileManager.default.temporaryDirectory.appendingPathComponent("mp4", isDirectory: true)

    func start(_ recording: RecordingEntry) {
        guard progress == nil else { return }
        progress = 0
        title = recording.title
        clean()
        try? FileManager.default.createDirectory(at: Self.folder, withIntermediateDirectories: true)
        let target = Self.folder.appendingPathComponent(SharedRecording(recording: recording).name + ".mp4")
        task = Task.detached(priority: .userInitiated) { [weak self] in
            var shown = 0.0
            let result = Mp4Writer.writeRecording(recording.file, to: target.path, title: recording.title) { done in
                if done - shown >= 0.01 {
                    shown = done
                    Task { @MainActor in self?.show(done) }
                }
                return !Task.isCancelled
            }
            await self?.finish(result, target)
        }
    }

    func stop() { task?.cancel() }

    func clean() { try? FileManager.default.removeItem(at: Self.folder) }

    private func show(_ done: Double) {
        if progress != nil { progress = done }
    }

    private func finish(_ result: Mp4WriterResult, _ target: URL) {
        progress = nil
        task = nil
        switch result {
        case .done: file = Made(url: target)
        case .stopped: break
        case .noSpace: problem = "Not enough space for the MP4."
        case .unsupported: problem = "This channel's video can't go into an MP4. Use Share instead."
        default: problem = "The MP4 couldn't be made."
        }
    }
}

struct ShareSheet: UIViewControllerRepresentable {
    let file: URL

    func makeUIViewController(context: Context) -> UIActivityViewController {
        UIActivityViewController(activityItems: [file], applicationActivities: nil)
    }

    func updateUIViewController(_ controller: UIActivityViewController, context: Context) {}
}
