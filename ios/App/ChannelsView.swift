// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

struct ChannelsView: View {
    @EnvironmentObject private var core: TvCore
    @Binding var playing: ChannelItem?
    @State private var search = ""
    @State private var scanning = false

    var body: some View {
        NavigationStack {
            Group {
                if core.servers.isEmpty {
                    ContentUnavailableView(
                        "No servers found",
                        systemImage: "antenna.radiowaves.left.and.right",
                        description: Text("Searching the network. You can also add a server by address in Settings."))
                } else if core.channels.isEmpty && search.isEmpty {
                    if core.status.loadingChannels {
                        ProgressView("Loading channels…")
                    } else {
                        ContentUnavailableView {
                            Label("No channels", systemImage: "list.bullet")
                        } description: {
                            Text("This server has no channel list of its own. Search for the channels it receives.")
                        } actions: {
                            Button("Search for Channels") { scanning = true }
                        }
                    }
                } else {
                    List(core.channels) { channel in
                        Button {
                            core.play(channel)
                            playing = channel
                        } label: {
                            ChannelRow(channel: channel,
                                       current: channel.id == core.status.currentChannel)
                        }
                        .disabled(!channel.playable)
                    }
                    .listStyle(.plain)
                    .refreshable { await core.importServerList() }
                }
            }
            .sheet(isPresented: $scanning) { ScanView() }
            .navigationTitle(core.currentServer?.name ?? "Channels")
            .navigationBarTitleDisplayMode(.inline)
            .searchable(text: $search, prompt: "Search channels")
            .onChange(of: search) { core.setFilter(search) }
            .toolbar {
                if core.servers.count > 1 {
                    ToolbarItem(placement: .topBarTrailing) {
                        Menu {
                            ForEach(core.servers) { server in
                                Button {
                                    core.selectServer(server)
                                } label: {
                                    if server.id == core.status.currentServer {
                                        Label(server.name, systemImage: "checkmark")
                                    } else {
                                        Text(server.name)
                                    }
                                }
                            }
                        } label: {
                            Image(systemName: "server.rack")
                        }
                    }
                }
            }
        }
    }
}

struct ChannelRow: View {
    let channel: ChannelItem
    let current: Bool

    var body: some View {
        HStack(spacing: 12) {
            ChannelBadge(channel: channel)
            VStack(alignment: .leading, spacing: 3) {
                HStack(spacing: 6) {
                    Text(channel.name)
                        .font(.body.weight(current ? .semibold : .regular))
                        .lineLimit(1)
                    if channel.hd {
                        Text("HD").font(.caption2.weight(.bold)).foregroundStyle(.secondary)
                    }
                    if channel.scrambled {
                        Image(systemName: "lock.fill").font(.caption2).foregroundStyle(.secondary)
                    }
                }
                if !channel.nowTitle.isEmpty {
                    Text(channel.nowTitle)
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                    ProgressView(value: channel.nowProgress)
                        .tint(.secondary)
                        .scaleEffect(y: 0.6)
                }
            }
            Spacer(minLength: 0)
            Text("\(channel.number)")
                .font(.footnote.monospacedDigit())
                .foregroundStyle(.tertiary)
        }
        .contentShape(Rectangle())
        .foregroundStyle(.primary)
    }
}

struct ChannelBadge: View {
    let channel: ChannelItem

    var body: some View {
        ZStack {
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .fill(color.gradient)
            if let logo = channel.logo {
                AsyncImage(url: logo) { image in
                    image.resizable().scaledToFit().padding(4)
                } placeholder: {
                    initials
                }
            } else {
                initials
            }
        }
        .frame(width: 48, height: 36)
    }

    private var initials: some View {
        Text(channel.initials)
            .font(.caption.weight(.bold))
            .foregroundStyle(.white)
    }

    // A steady colour per channel name.
    private var color: Color {
        let hues: [Double] = [0.0, 0.08, 0.15, 0.33, 0.45, 0.55, 0.62, 0.75, 0.85, 0.93]
        let sum = channel.name.unicodeScalars.reduce(0) { $0 &+ Int($1.value) }
        return Color(hue: hues[sum % hues.count], saturation: 0.55, brightness: 0.7)
    }
}
