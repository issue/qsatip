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
    @State private var menuOpen = false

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

    /// The controls stay while in use and while paused; a tap still hides them.
    private var keepControls: Bool {
        menuOpen || scrubbing != nil || (core.status.paused && !core.ended)
    }

    /// No picture yet, or no data coming in.
    private var waiting: Bool {
        (!core.status.videoRunning && !core.ended) || (recording == nil && core.status.dataMissing)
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

            if controlsShown {
                shade.transition(.opacity)
            }
            centre
            if controlsShown {
                edges.transition(.opacity)
            }
        }
        .contentShape(Rectangle())
        .onTapGesture { toggleControls() }
        .simultaneousGesture(MagnifyGesture().onChanged { pinch in
            if pinch.magnification > 1.1 && !core.fillScreen {
                core.fillScreen = true
            } else if pinch.magnification < 0.9 && core.fillScreen {
                core.fillScreen = false
            }
        })
        .onAppear { scheduleHide() }
        .onChange(of: keepControls) { scheduleHide() }
        // Glass on a black picture: light mode would make the controls grey.
        .environment(\.colorScheme, .dark)
        .statusBarHidden(!controlsShown)
        .persistentSystemOverlays(controlsShown ? .automatic : .hidden)
    }

    private var shade: some View {
        LinearGradient(stops: [.init(color: .black.opacity(0.45), location: 0),
                               .init(color: .black.opacity(0.15), location: 0.35),
                               .init(color: .black.opacity(0.2), location: 0.55),
                               .init(color: .black.opacity(0.75), location: 1)],
                       startPoint: .top, endPoint: .bottom)
            .ignoresSafeArea()
            .allowsHitTesting(false)
    }

    /// The spinner replaces the play button and also shows without the controls.
    private var centre: some View {
        ZStack {
            if waiting {
                ProgressView()
                    .controlSize(.large)
                    .tint(.white)
                if recording == nil && !core.status.message.isEmpty {
                    Text(core.status.message)
                        .font(.subheadline)
                        .multilineTextAlignment(.center)
                        .padding(.horizontal, 40)
                        .offset(y: 64)
                }
            }
            if controlsShown {
                transportButtons.transition(.opacity)
            }
        }
        .foregroundStyle(.white)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .ignoresSafeArea()
    }

    private var transportButtons: some View {
        HStack(spacing: 36) {
            if hasTimeline {
                circleButton("Back 10 Seconds", icon: "gobackward.10", font: .title2, size: 60) {
                    core.skip(-10)
                    scheduleHide()
                }
            }
            circleButton(core.ended ? "Play Again" : core.status.paused ? "Play" : "Pause",
                         icon: core.ended ? "arrow.counterclockwise" : core.status.paused ? "play.fill" : "pause.fill",
                         font: .largeTitle, size: 80) {
                if core.ended {
                    core.seek(to: 0)
                    core.setPaused(false)
                } else {
                    core.setPaused(!core.status.paused)
                }
                scheduleHide()
            }
            .opacity(waiting ? 0 : 1)
            .disabled(waiting)
            if hasTimeline {
                let atEnd = core.playerMode == .timeshift && core.atLiveEdge
                circleButton("Forward 30 Seconds", icon: "goforward.30", font: .title2, size: 60) {
                    core.skip(30)
                    scheduleHide()
                }
                .disabled(atEnd)
                .opacity(atEnd ? 0.4 : 1)
            }
        }
    }

    private var edges: some View {
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                circleButton("Close", icon: "xmark", font: .body.weight(.semibold), size: 44) {
                    core.stop()
                    dismiss()
                }
                if core.pipPossible {
                    circleButton("Picture in Picture", icon: "pip.enter", font: .body.weight(.semibold), size: 44) {
                        core.pictureInPicture.start()
                    }
                }
                Spacer()
                HStack(spacing: 0) { extraButtons }
                    .padding(.horizontal, 4)
                    .glassBackground(in: .capsule, interactive: true)
            }
            Spacer()
            VStack(alignment: .leading, spacing: 4) {
                if !subtitle.isEmpty {
                    Text(subtitle)
                        .font(.subheadline.weight(.medium))
                        .foregroundStyle(.white.opacity(0.85))
                }
                HStack {
                    Text(title)
                        .font(.title3.weight(.semibold))
                    Spacer()
                    if !hasTimeline && recording == nil && !waiting { liveLabel }
                }
                if hasTimeline { timeline }
            }
            .lineLimit(1)
        }
        .foregroundStyle(.white)
        .padding(.horizontal)
        .padding(.vertical, 12)
    }

    private func circleButton(_ label: LocalizedStringKey, icon: String, font: Font, size: CGFloat,
                              action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: icon)
                .font(font)
                .frame(width: size, height: size)
                .contentShape(.circle)
        }
        .buttonStyle(.plain)
        .glassBackground(in: .circle, interactive: true)
        .accessibilityLabel(label)
    }

    @ViewBuilder private var extraButtons: some View {
        if recording == nil {
            Button {
                core.toggleRecording()
                scheduleHide()
            } label: {
                Image(systemName: core.status.recordingCurrent ? "stop.circle.fill" : "record.circle")
                    .font(.body.weight(.semibold))
                    .foregroundStyle(core.status.recordingCurrent ? .red : .white)
                    .frame(width: 44, height: 44)
                    .contentShape(.rect)
            }
            .buttonStyle(.plain)
            .accessibilityLabel(core.status.recordingCurrent ? "Stop Recording" : "Record")
        }

        if core.audioTracks.count > 1 {
            PlayerMenu(label: "Sound", icon: "waveform", isOpen: $menuOpen, tracks: core.audioTracks.map { track in
                .init(title: track.title, on: track.streamIndex == core.selectedAudio) { core.selectAudio(track) }
            })
        }

        if !core.subtitleTracks.isEmpty {
            PlayerMenu(label: "Subtitles", icon: core.selectedSubtitles >= 0 ? "captions.bubble.fill" : "captions.bubble",
                       isOpen: $menuOpen,
                       tracks: [.init(title: String(localized: "Off"), on: core.selectedSubtitles < 0) { core.selectSubtitles(nil) }]
                           + core.subtitleTracks.map { track in
                .init(title: track.title, on: track.trackId == core.selectedSubtitles) { core.selectSubtitles(track) }
            })
        }

        PlayerMenu(label: "More", icon: "ellipsis", isOpen: $menuOpen, tracks: [
            .init(title: String(localized: "Fill Screen"), on: core.fillScreen) { core.fillScreen.toggle() },
        ], note: core.status.hasSignal && recording == nil ? String(localized: "Signal: \(core.status.signalLevel) %") : "")
    }

    private var liveLabel: some View {
        HStack(spacing: 6) {
            Circle().fill(.red).frame(width: 8, height: 8)
            Text("LIVE").font(.footnote.weight(.bold))
        }
    }

    private var channelName: String {
        core.status.channelName.isEmpty ? channel?.name ?? "" : core.status.channelName
    }

    private var title: String {
        if let recording { return recording.title }
        return core.status.nowTitle.isEmpty ? channelName : core.status.nowTitle
    }

    private var subtitle: String {
        if let recording {
            return "\(recording.channelName) · \(recording.start.formatted(date: .abbreviated, time: .shortened))"
        }
        return core.status.nowTitle.isEmpty ? "" : channelName
    }

    /// For timeshift the right end is live; for a recording its end.
    private var timeline: some View {
        let position = scrubbing ?? core.position
        let left = "−" + Self.time(core.duration - position)
        return VStack(spacing: 0) {
            Scrubber(position: core.position, duration: core.duration, scrubbing: $scrubbing) { core.seek(to: $0) }
            HStack {
                if core.playerMode == .timeshift {
                    if core.atLiveEdge && scrubbing == nil {
                        Spacer()
                        liveLabel
                    } else {
                        Text(left)
                        Spacer()
                        Button {
                            core.goLive()
                            scheduleHide()
                        } label: {
                            Text("Go to Live")
                                .font(.footnote.weight(.semibold))
                                .padding(.horizontal, 14)
                                .frame(height: 32)
                                .contentShape(.capsule)
                        }
                        .buttonStyle(.plain)
                        .glassBackground(in: .capsule, interactive: true)
                    }
                } else {
                    Text(Self.time(position))
                    Spacer()
                    Text(left)
                }
            }
            .font(.footnote.weight(.medium).monospacedDigit())
            // Fixed, as "Go to Live" is higher than the text.
            .frame(height: 32)
        }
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
        if Demo.on || keepControls { return }
        hideTask = Task {
            try? await Task.sleep(for: .seconds(4))
            guard !Task.isCancelled else { return }
            withAnimation(.easeInOut(duration: 0.3)) { controlsShown = false }
        }
    }
}

/// Slider without a knob; drags are relative to the current position.
private struct Scrubber: View {
    let position: Double
    let duration: Double
    @Binding var scrubbing: Double?
    let seek: (Double) -> Void
    @State private var start: Double?
    @GestureState private var dragging = false

    var body: some View {
        GeometryReader { area in
            let shown = min(max((scrubbing ?? position) / max(duration, 1), 0), 1)
            ZStack(alignment: .leading) {
                Rectangle().fill(.white.opacity(0.3))
                Rectangle().fill(.white).frame(width: area.size.width * shown)
            }
            .frame(height: scrubbing == nil ? 7 : 12)
            .clipShape(.capsule)
            .frame(maxHeight: .infinity)
            .contentShape(.rect)
            .gesture(DragGesture(minimumDistance: 3)
                .updating($dragging) { _, state, _ in state = true }
                .onChanged { drag in
                    let from = start ?? position
                    start = from
                    scrubbing = min(max(from + drag.translation.width / max(area.size.width, 1) * duration, 0), duration)
                }
                .onEnded { _ in
                    if let to = scrubbing { seek(to) }
                })
        }
        .frame(height: 32)
        .animation(.easeOut(duration: 0.15), value: scrubbing == nil)
        // onEnded isn't called for a cancelled drag.
        .onChange(of: dragging) {
            if !dragging {
                start = nil
                scrubbing = nil
            }
        }
        .onDisappear { scrubbing = nil }
        .accessibilityElement()
        .accessibilityLabel("Position")
        .accessibilityValue(PlayerView.time(position))
        .accessibilityAdjustableAction { direction in
            seek(min(max(position + (direction == .increment ? 30 : -10), 0), duration))
        }
    }
}
