// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

struct RecordingsView: View {
    @EnvironmentObject private var core: TvCore
    @State private var renaming: RecordingEntry?
    @State private var name = ""
    @State private var deleting: RecordingEntry?
    @StateObject private var mp4 = Mp4Export()

    private var running: [RecordingEntry] { core.recordings.filter { $0.state == .recording } }
    private var planned: [RecordingEntry] { core.recordings.filter { $0.state == .scheduled } }
    private var finished: [RecordingEntry] {
        core.recordings.filter { $0.state != .recording && $0.state != .scheduled }
    }

    var body: some View {
        NavigationStack {
            Group {
                if core.recordings.isEmpty {
                    ContentUnavailableView(
                        "No recordings",
                        systemImage: "record.circle",
                        description: Text("Record what plays with the button in the player, or plan a programme in the Guide."))
                } else {
                    List {
                        section("Recording Now", running)
                        section("Planned", planned)
                        section("Recordings", finished)
                        Section {
                        } footer: {
                            Text("Recordings run only while QSatIP is open, or while it plays in the background. Keep the app open for planned ones.")
                        }
                    }
                }
            }
            .safeAreaInset(edge: .bottom) {
                if let progress = mp4.progress {
                    HStack(spacing: 16) {
                        ProgressView("Making an MP4 of “\(mp4.title)”", value: progress)
                            .lineLimit(1)
                        Button("Stop") { mp4.stop() }
                    }
                    .padding()
                    .background(.bar)
                }
            }
            .sheet(item: $mp4.file, onDismiss: { mp4.clean() }) { ShareSheet(file: $0.url) }
            .alert(mp4.problem ?? "", isPresented: Binding(get: { mp4.problem != nil }, set: { if !$0 { mp4.problem = nil } })) {
                Button("OK", role: .cancel) {}
            }
            .navigationTitle("Recordings")
            .navigationBarTitleDisplayMode(.inline)
            .alert("Rename Recording", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } })) {
                TextField("Name", text: $name)
                Button("Rename") {
                    if let r = renaming { core.renameRecording(r, to: name) }
                }
                Button("Cancel", role: .cancel) {}
            }
            .confirmationDialog("Delete “\(deleting?.title ?? "")”?",
                                isPresented: Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } }),
                                titleVisibility: .visible) {
                Button("Delete Recording", role: .destructive) {
                    if let r = deleting { core.removeRecording(r, deleteFile: true) }
                }
            } message: {
                Text("The file is deleted as well.")
            }
        }
    }

    @ViewBuilder private func section(_ title: LocalizedStringKey, _ items: [RecordingEntry]) -> some View {
        if !items.isEmpty {
            Section(title) {
                ForEach(items) { r in
                    Button {
                        core.play(r)
                    } label: {
                        RecordingRow(recording: r)
                    }
                    .buttonStyle(.plain)
                    .disabled(!r.playable)
                    .swipeActions(edge: .trailing) { actions(r) }
                    .contextMenu {
                        if r.playable {
                            Button { core.play(r) } label: { Label("Play", systemImage: "play") }
                        }
                        if r.state == .done && !r.files.isEmpty {
                            ShareLink(item: SharedRecording(recording: r), preview: SharePreview(r.title)) {
                                Label("Share…", systemImage: "square.and.arrow.up")
                            }
                            Button { mp4.start(r) } label: { Label("Share as MP4…", systemImage: "film") }
                                .disabled(mp4.progress != nil)
                        }
                        if r.state != .scheduled {
                            Button {
                                name = r.title
                                renaming = r
                            } label: { Label("Rename…", systemImage: "pencil") }
                        }
                        actions(r)
                    }
                }
            }
        }
    }

    @ViewBuilder private func actions(_ r: RecordingEntry) -> some View {
        switch r.state {
        case .recording:
            Button { core.stopRecording(r) } label: { Label("Stop", systemImage: "stop.circle") }
                .tint(.orange)
        case .scheduled:
            Button(role: .destructive) { core.removeRecording(r, deleteFile: false) } label: {
                Label("Cancel", systemImage: "xmark.circle")
            }
        case .failed, .missed:
            if r.end > .now {
                Button { core.retryRecording(r) } label: { Label("Try Again", systemImage: "arrow.clockwise") }
                    .tint(.blue)
            }
            Button(role: .destructive) { deleting = r } label: { Label("Delete", systemImage: "trash") }
        case .done:
            Button(role: .destructive) { deleting = r } label: { Label("Delete", systemImage: "trash") }
        }
    }
}

struct RecordingRow: View {
    let recording: RecordingEntry

    var body: some View {
        HStack(spacing: 12) {
            icon
                .font(.title3)
                .frame(width: 32)
            VStack(alignment: .leading, spacing: 3) {
                Text(recording.title)
                    .font(.body)
                    .lineLimit(2)
                Text(details)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
                    .lineLimit(2)
                if !recording.error.isEmpty && recording.state != .done {
                    Text(recording.error)
                        .font(.footnote)
                        .foregroundStyle(.red)
                        .lineLimit(2)
                }
            }
            Spacer(minLength: 0)
        }
        .contentShape(Rectangle())
    }

    @ViewBuilder private var icon: some View {
        switch recording.state {
        case .recording:
            Image(systemName: recording.waiting ? "hourglass" : "record.circle.fill")
                .foregroundStyle(.red)
                .symbolEffect(.pulse, isActive: !recording.waiting)
        case .scheduled:
            Image(systemName: "clock").foregroundStyle(.secondary)
        case .done:
            Image(systemName: "play.rectangle").foregroundStyle(.tint)
        case .failed, .missed:
            Image(systemName: "exclamationmark.triangle").foregroundStyle(.orange)
        }
    }

    private var details: String {
        var parts = [recording.channelName,
                     recording.start.formatted(date: .abbreviated, time: .shortened)]
        let minutes = Int(recording.end.timeIntervalSince(recording.start) / 60)
        if minutes > 0 { parts.append("\(minutes) min") }
        if recording.bytes > 0 {
            parts.append(ByteCountFormatter.string(fromByteCount: Int64(recording.bytes), countStyle: .file))
        }
        return parts.joined(separator: " · ")
    }
}
