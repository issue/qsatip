// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

struct PlayerView: View {
    @EnvironmentObject private var core: TvCore
    @Environment(\.dismiss) private var dismiss
    let channel: ChannelItem?
    let recording: RecordingEntry?
    @State private var controlsShown = true
    @State private var hideTask: Task<Void, Never>?
    // While the slider is dragged: where it is.
    @State private var scrubbing: Double?

    init(channel: ChannelItem) {
        self.channel = channel
        recording = nil
    }

    init(recording: RecordingEntry) {
        channel = nil
        self.recording = recording
    }

    private var hasTimeline: Bool {
        (core.playerMode == .timeshift || core.playerMode == .file) && core.duration > 0
    }

    var body: some View {
        ZStack {
            Color.black.ignoresSafeArea()
            if Demo.on {
                DemoPicture()
            } else {
                VideoView()
                    .ignoresSafeArea()
            }

            // Before the first picture, or while no data comes and the picture stands still.
            if (!core.status.videoRunning && !core.ended) || (recording == nil && core.status.dataMissing) {
                VStack(spacing: 12) {
                    ProgressView().tint(.white)
                    if recording == nil && !core.status.message.isEmpty {
                        Text(core.status.message)
                            .font(.subheadline)
                            .foregroundStyle(.white.opacity(0.8))
                    }
                }
            }

            if controlsShown {
                controls.transition(.opacity)
            }
        }
        .contentShape(Rectangle())
        .onTapGesture { toggleControls() }
        .simultaneousGesture(MagnifyGesture().onChanged { pinch in
            if pinch.magnification > 1.1 {
                core.fillScreen = true
            } else if pinch.magnification < 0.9 {
                core.fillScreen = false
            }
        })
        .onAppear { scheduleHide() }
        // Glass on a black picture: light mode would make the controls grey.
        .environment(\.colorScheme, .dark)
        .statusBarHidden(!controlsShown)
        .persistentSystemOverlays(controlsShown ? .automatic : .hidden)
    }

    private var controls: some View {
        VStack {
            HStack(alignment: .top) {
                VStack(alignment: .leading, spacing: 4) {
                    Text(title)
                        .font(.headline)
                    if !subtitle.isEmpty {
                        Text(subtitle)
                            .font(.subheadline)
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                    }
                }
                Spacer()
                if recording == nil {
                    Button {
                        core.toggleRecording()
                        scheduleHide()
                    } label: {
                        Image(systemName: core.status.recordingCurrent ? "stop.circle.fill" : "record.circle")
                            .font(.body.weight(.semibold))
                            .foregroundStyle(core.status.recordingCurrent ? .red : .white)
                            .frame(width: 44, height: 44)
                    }
                    .glassButton()
                    .accessibilityLabel(core.status.recordingCurrent ? "Stop Recording" : "Record")
                }
                Button {
                    core.stop()
                    dismiss()
                } label: {
                    Image(systemName: "xmark")
                        .font(.body.weight(.semibold))
                        .frame(width: 44, height: 44)
                }
                .glassButton()
            }
            .padding()
            .glassBackground(in: .rect(cornerRadius: 24))
            .padding(.horizontal)

            Spacer()

            if hasTimeline {
                timeline
                    .padding(.horizontal)
                    .padding(.bottom, 8)
            }

            // One row where it fits, else two: wider than the screen, the
            // controls would stretch the whole player past its edges.
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 20) {
                    transportButtons
                    extraButtons
                }
                VStack(spacing: 12) {
                    HStack(spacing: 20) { transportButtons }
                    HStack(spacing: 20) { extraButtons }
                }
            }
            .padding(.horizontal)
            .padding(.bottom)
        }
        .foregroundStyle(.white)
    }

    @ViewBuilder private var transportButtons: some View {
        if hasTimeline {
            Button {
                core.skip(-10)
                scheduleHide()
            } label: {
                Image(systemName: "gobackward.10")
                    .font(.title2)
                    .frame(width: 56, height: 56)
            }
            .glassButton()
        }

        Button {
            if core.ended {
                core.seek(to: 0)
                core.setPaused(false)
            } else {
                core.setPaused(!core.status.paused)
            }
            scheduleHide()
        } label: {
            Image(systemName: core.ended ? "arrow.counterclockwise" : core.status.paused ? "play.fill" : "pause.fill")
                .font(.title2)
                .frame(width: 56, height: 56)
        }
        .glassButton()

        if hasTimeline {
            Button {
                core.skip(30)
                scheduleHide()
            } label: {
                Image(systemName: "goforward.30")
                    .font(.title2)
                    .frame(width: 56, height: 56)
            }
            .glassButton()
            .disabled(core.playerMode == .timeshift && core.atLiveEdge)
        }
    }

    @ViewBuilder private var extraButtons: some View {
        if core.pipPossible {
            Button {
                core.pictureInPicture.start()
            } label: {
                Image(systemName: "pip.enter")
                    .font(.title2)
                    .frame(width: 56, height: 56)
            }
            .glassButton()
        }

        if core.audioTracks.count > 1 {
            Menu {
                Picker("Sound", selection: Binding(
                    get: { core.selectedAudio },
                    set: { index in
                        if let track = core.audioTracks.first(where: { $0.streamIndex == index }) {
                            core.selectAudio(track)
                        }
                    })) {
                    ForEach(core.audioTracks, id: \.streamIndex) { track in
                        Text(track.title).tag(track.streamIndex)
                    }
                }
            } label: {
                Image(systemName: "waveform")
                    .font(.title2)
                    .frame(width: 56, height: 56)
            }
            .glassButton()
        }

        if !core.subtitleTracks.isEmpty {
            Menu {
                Picker("Subtitles", selection: Binding(
                    get: { core.selectedSubtitles },
                    set: { id in
                        core.selectSubtitles(core.subtitleTracks.first { $0.trackId == id })
                    })) {
                    Text("Off").tag(-1)
                    ForEach(core.subtitleTracks, id: \.trackId) { track in
                        Text(track.title).tag(track.trackId)
                    }
                }
            } label: {
                Image(systemName: core.selectedSubtitles >= 0 ? "captions.bubble.fill" : "captions.bubble")
                    .font(.title2)
                    .frame(width: 56, height: 56)
            }
            .glassButton()
        }

        if core.status.hasSignal && recording == nil {
            Label("\(core.status.signalLevel) %", systemImage: "antenna.radiowaves.left.and.right")
                .font(.footnote.monospacedDigit())
                .padding(.horizontal, 14)
                .padding(.vertical, 10)
                .glassBackground(in: .capsule)
        }
    }

    private var title: String {
        if let recording { return recording.title }
        return core.status.channelName.isEmpty ? channel?.name ?? "" : core.status.channelName
    }

    private var subtitle: String {
        if let recording {
            return "\(recording.channelName) · \(recording.start.formatted(date: .abbreviated, time: .shortened))"
        }
        return core.status.nowTitle
    }

    /// For timeshift the right end is live; for a recording its end.
    private var timeline: some View {
        VStack(spacing: 4) {
            Slider(value: Binding(get: { scrubbing ?? core.position },
                                  set: { scrubbing = $0 }),
                   in: 0...max(core.duration, 1)) { editing in
                if !editing, let to = scrubbing {
                    core.seek(to: to)
                    scrubbing = nil
                }
                scheduleHide()
            }
            .tint(.white)
            HStack {
                if core.playerMode == .timeshift {
                    Text("−" + Self.time(core.duration - (scrubbing ?? core.position)))
                        .monospacedDigit()
                    Spacer()
                    Button {
                        core.goLive()
                        scheduleHide()
                    } label: {
                        Label("Live", systemImage: "circle.fill")
                            .labelStyle(.titleAndIcon)
                            .font(.caption.weight(.bold))
                            .foregroundStyle(core.atLiveEdge ? .red : .white)
                    }
                    .disabled(core.atLiveEdge)
                } else {
                    Text(Self.time(scrubbing ?? core.position))
                        .monospacedDigit()
                    Spacer()
                    Text(Self.time(core.duration))
                        .monospacedDigit()
                }
            }
            .font(.caption)
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 12)
        .glassBackground(in: .rect(cornerRadius: 20))
    }

    static func time(_ seconds: Double) -> String {
        let s = max(0, Int(seconds.rounded()))
        return s >= 3600 ? String(format: "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60)
                         : String(format: "%d:%02d", s / 60, s % 60)
    }

    private func toggleControls() {
        withAnimation(.easeInOut(duration: 0.2)) { controlsShown.toggle() }
        if controlsShown { scheduleHide() }
    }

    private func scheduleHide() {
        hideTask?.cancel()
        if Demo.on { return }
        hideTask = Task {
            try? await Task.sleep(for: .seconds(4))
            guard !Task.isCancelled else { return }
            withAnimation(.easeInOut(duration: 0.3)) { controlsShown = false }
        }
    }
}
