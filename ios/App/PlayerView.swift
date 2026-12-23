// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

struct PlayerView: View {
    @EnvironmentObject private var core: TvCore
    @Environment(\.dismiss) private var dismiss
    let channel: ChannelItem
    @State private var controlsShown = true
    @State private var hideTask: Task<Void, Never>?

    var body: some View {
        ZStack {
            Color.black.ignoresSafeArea()
            VideoView()
                .ignoresSafeArea()

            if !core.status.videoRunning {
                VStack(spacing: 12) {
                    ProgressView().tint(.white)
                    if !core.status.message.isEmpty {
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
        .onAppear { scheduleHide() }
        .statusBarHidden(!controlsShown)
        .persistentSystemOverlays(controlsShown ? .automatic : .hidden)
    }

    private var controls: some View {
        VStack {
            HStack(alignment: .top) {
                VStack(alignment: .leading, spacing: 4) {
                    Text(core.status.channelName.isEmpty ? channel.name : core.status.channelName)
                        .font(.headline)
                    if !core.status.nowTitle.isEmpty {
                        Text(core.status.nowTitle)
                            .font(.subheadline)
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                    }
                }
                Spacer()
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

            HStack(spacing: 24) {
                Button {
                    core.setPaused(!core.status.paused)
                    scheduleHide()
                } label: {
                    Image(systemName: core.status.paused ? "play.fill" : "pause.fill")
                        .font(.title2)
                        .frame(width: 56, height: 56)
                }
                .glassButton()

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

                if core.status.hasSignal {
                    Label("\(core.status.signalLevel) %", systemImage: "antenna.radiowaves.left.and.right")
                        .font(.footnote.monospacedDigit())
                        .padding(.horizontal, 14)
                        .padding(.vertical, 10)
                        .glassBackground(in: .capsule)
                }
            }
            .padding(.bottom)
        }
        .foregroundStyle(.white)
    }

    private func toggleControls() {
        withAnimation(.easeInOut(duration: 0.2)) { controlsShown.toggle() }
        if controlsShown { scheduleHide() }
    }

    private func scheduleHide() {
        hideTask?.cancel()
        hideTask = Task {
            try? await Task.sleep(for: .seconds(4))
            guard !Task.isCancelled else { return }
            withAnimation(.easeInOut(duration: 0.3)) { controlsShown = false }
        }
    }
}
