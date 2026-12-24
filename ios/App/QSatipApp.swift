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
    @State private var tab = ["guide": 1, "recordings": 2].first { $0.key == Demo.screen }?.value ?? 0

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
        TabView(selection: $tab) {
            Tab("Channels", systemImage: "tv", value: 0) {
                ChannelsView(playing: $core.presented)
            }
            Tab("Guide", systemImage: "calendar", value: 1) {
                GuideView()
            }
            Tab("Recordings", systemImage: "record.circle", value: 2) {
                RecordingsView()
            }
            Tab("Settings", systemImage: "gearshape", value: 3) {
                SettingsView()
            }
        }
        // Presentations get the core passed on: as an iPad app on a Mac they
        // don't inherit it.
        .fullScreenCover(item: target) { target in
            Group {
                switch target {
                case .channel(let channel): PlayerView(channel: channel)
                case .recording(let recording): PlayerView(recording: recording)
                }
            }
            .environmentObject(core)
        }
    }
}
