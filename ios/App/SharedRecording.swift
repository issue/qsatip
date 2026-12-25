// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import CoreTransferable
import UniformTypeIdentifiers

/// A recording for the share sheet: one file named after its title, even when it is kept in several.
struct SharedRecording: Transferable {
    let recording: RecordingEntry

    static var transferRepresentation: some TransferRepresentation {
        FileRepresentation(exportedContentType: .mpeg2TransportStream) { shared in
            SentTransferredFile(try shared.makeFile())
        }
    }

    private var name: String {
        let bad = CharacterSet(charactersIn: "\\/:*?\"<>|").union(.controlCharacters)
        let clean = String(recording.title.components(separatedBy: bad).joined(separator: "_").prefix(80))
            .trimmingCharacters(in: CharacterSet(charactersIn: " ."))
        guard clean.isEmpty || recording.title == recording.channelName else { return clean }
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.dateFormat = "yyyy-MM-dd HHmm"
        return "\(clean) \(format.string(from: recording.start))".trimmingCharacters(in: .whitespaces)
    }

    private func makeFile() throws -> URL {
        let files = FileManager.default
        let folder = files.temporaryDirectory.appendingPathComponent("shared", isDirectory: true)
        // What was shared before is no longer needed.
        try? files.removeItem(at: folder)
        try files.createDirectory(at: folder, withIntermediateDirectories: true)
        let target = folder.appendingPathComponent(name + ".ts")
        let parts = recording.files.map { URL(fileURLWithPath: $0) }
        guard let first = parts.first else { throw CocoaError(.fileNoSuchFile) }
        // Takes no space: the system shares the blocks of a copied file.
        try files.copyItem(at: first, to: target)
        guard parts.count > 1 else { return target }
        do {
            let out = try FileHandle(forWritingTo: target)
            defer { try? out.close() }
            try out.seekToEnd()
            for part in parts.dropFirst() {
                let input = try FileHandle(forReadingFrom: part)
                defer { try? input.close() }
                while try autoreleasepool(invoking: {
                    guard let data = try input.read(upToCount: 1 << 20), !data.isEmpty else { return false }
                    try out.write(contentsOf: data)
                    return true
                }) {}
            }
        } catch {
            try? files.removeItem(at: target)
            throw error
        }
        return target
    }
}
