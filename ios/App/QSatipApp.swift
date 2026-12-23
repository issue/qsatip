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

struct RootView: View {
    @EnvironmentObject private var core: TvCore
    @State private var playing: ChannelItem?

    var body: some View {
        TabView {
            Tab("Channels", systemImage: "tv") {
                ChannelsView(playing: $playing)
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
        .fullScreenCover(item: $playing) { channel in
            PlayerView(channel: channel)
        }
    }
}
