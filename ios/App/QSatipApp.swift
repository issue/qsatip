// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import AVFoundation
import SwiftUI

@main
struct QSatipApp: App {
    @StateObject private var core = TvCore.shared

    init() {
        // TV sound plays with the silent switch on and in the background.
        try? AVAudioSession.sharedInstance().setCategory(.playback, mode: .moviePlayback)
        TvCore.shared.start()
    }

    var body: some Scene {
        WindowGroup {
            RootView()
                .environmentObject(core)
        }
    }
}

/// What the full-screen player shows.
enum PlayerTarget: Identifiable {
    case channel(ChannelItem)
    case recording(RecordingEntry)

    var id: String {
        switch self {
        case .channel(let c): return "channel-\(c.id)"
        case .recording(let r): return "recording-\(r.id)"
        }
    }
}

struct RootView: View {
    @EnvironmentObject private var core: TvCore

    private var target: Binding<PlayerTarget?> {
        Binding {
            if let r = core.presentedRecording { return .recording(r) }
            if let c = core.presented { return .channel(c) }
            return nil
        } set: { value in
            if value == nil {
                core.presented = nil
                core.presentedRecording = nil
            }
        }
    }

    var body: some View {
        TabView {
            Tab("Channels", systemImage: "tv") {
                ChannelsView(playing: $core.presented)
            }
            Tab("Guide", systemImage: "calendar") {
                GuideView()
            }
            Tab("Recordings", systemImage: "record.circle") {
                RecordingsView()
            }
            Tab("Settings", systemImage: "gearshape") {
                SettingsView()
            }
        }
        .fullScreenCover(item: target) { target in
            switch target {
            case .channel(let channel): PlayerView(channel: channel)
            case .recording(let recording): PlayerView(recording: recording)
            }
        }
    }
}
