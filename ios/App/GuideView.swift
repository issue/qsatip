// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

/// What the guide shows next to the list: a channel's programmes, or one
/// programme from the search.
enum GuideSelection: Hashable {
    case channel(Int)
    case event(GuideEventItem)
}

/// Channels and programmes side by side on the iPad; on the iPhone the
/// programmes come after the list.
struct GuideView: View {
    @EnvironmentObject private var core: TvCore
    @State private var search = ""
    @State private var results: [GuideEventItem] = []
    @State private var confirmUpdate = false
    @State private var selection: GuideSelection?

    private var guideChannels: [ChannelItem] { core.channels.filter(\.hasGuide) }

    var body: some View {
        NavigationSplitView {
            Group {
                if !search.isEmpty {
                    searchResults
                } else if guideChannels.isEmpty && !core.guideUpdate.running {
                    ContentUnavailableView {
                        Label("No programme guide", systemImage: "calendar")
                    } description: {
                        Text("The guide comes with the channels you watch, or with an update of all channels.")
                    } actions: {
                        Button("Update Guide") { confirmUpdate = true }
                            .disabled(core.channels.isEmpty)
                    }
                } else {
                    List(selection: $selection) {
                        if core.guideUpdate.running {
                            UpdateSection()
                        }
                        ForEach(guideChannels) { channel in
                            NavigationLink(value: GuideSelection.channel(channel.id)) {
                                ChannelRow(channel: channel, current: channel.id == core.status.currentChannel)
                            }
                        }
                    }
                    .listStyle(.plain)
                }
            }
            .navigationTitle("Guide")
            .navigationBarTitleDisplayMode(.inline)
            .searchable(text: $search, prompt: "Search programmes")
            .task(id: "\(search)|\(core.guideVersion)") {
                guard !search.isEmpty else { return results = [] }
                // Wait for a pause in typing.
                try? await Task.sleep(for: .milliseconds(250))
                guard !Task.isCancelled else { return }
                results = core.searchGuide(search)
            }
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button {
                        confirmUpdate = true
                    } label: {
                        Image(systemName: "arrow.clockwise")
                    }
                    .disabled(core.guideUpdate.running || core.channels.isEmpty)
                }
            }
            .confirmationDialog("Update the guide of all channels?", isPresented: $confirmUpdate,
                                titleVisibility: .visible) {
                Button("Update Guide") { core.updateGuide() }
            } message: {
                Text("This visits every transponder and takes a few minutes. TV stops meanwhile.")
            }
        } detail: {
            NavigationStack {
                switch selection {
                case .channel(let index):
                    if let channel = core.channel(index) {
                        ChannelGuideView(channel: channel)
                    }
                case .event(let event):
                    EventView(event: event)
                case nil:
                    ContentUnavailableView("Choose a channel", systemImage: "calendar")
                }
            }
            .navigationDestination(for: GuideEventItem.self) { EventView(event: $0) }
            .id(selection)
        }
        .onAppear {
            if Demo.on && Demo.screen == "guide", selection == nil, let first = guideChannels.first {
                selection = .channel(first.id)
            }
        }
    }

    @ViewBuilder private var searchResults: some View {
        if results.isEmpty {
            ContentUnavailableView.search(text: search)
        } else {
            List(results, selection: $selection) { event in
                NavigationLink(value: GuideSelection.event(event)) {
                    EventRow(event: event, showChannel: true)
                }
            }
            .listStyle(.plain)
        }
    }
}

private struct UpdateSection: View {
    @EnvironmentObject private var core: TvCore

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                Text("Updating the guide")
                    .font(.subheadline.weight(.semibold))
                Spacer()
                Button("Cancel") { core.cancelGuideUpdate() }
                    .font(.subheadline)
                    .buttonStyle(.borderless)
            }
            ProgressView(value: core.guideUpdate.progress)
            if !core.guideUpdate.status.isEmpty {
                Text(core.guideUpdate.status)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
            Text(core.guideInBackground ? "You can use other apps meanwhile."
                                        : "Keep QSatIP open until the update is done.")
                .font(.footnote)
                .foregroundStyle(.secondary)
        }
        .padding(.vertical, 4)
    }
}

/// The programmes of one channel, by day.
struct ChannelGuideView: View {
    @EnvironmentObject private var core: TvCore
    let channel: ChannelItem
    @State private var events: [GuideEventItem] = []

    private var days: [(day: String, events: [GuideEventItem])] {
        var list: [(day: String, events: [GuideEventItem])] = []
        for e in events {
            if list.last?.day == e.day {
                list[list.count - 1].events.append(e)
            } else {
                list.append((e.day, [e]))
            }
        }
        return list
    }

    var body: some View {
        Group {
            if events.isEmpty {
                ContentUnavailableView("No programmes", systemImage: "calendar",
                                       description: Text("Nothing known for \(channel.name) yet."))
            } else {
                List {
                    ForEach(days, id: \.day) { day in
                        Section(day.day) {
                            ForEach(day.events) { event in
                                NavigationLink(value: event) {
                                    EventRow(event: event, showChannel: false)
                                }
                            }
                        }
                    }
                }
                .listStyle(.plain)
            }
        }
        .navigationTitle(channel.name)
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            if channel.playable {
                ToolbarItem(placement: .topBarTrailing) {
                    Button {
                        core.play(channel)
                        core.presented = channel
                    } label: {
                        Image(systemName: "play.fill")
                    }
                }
            }
        }
        .task(id: core.guideVersion) {
            events = core.guideEvents(channel)
        }
    }
}

struct EventRow: View {
    let event: GuideEventItem
    let showChannel: Bool

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 12) {
            Text(event.timeText.split(separator: "–").first.map(String.init) ?? "")
                .font(.subheadline.monospacedDigit())
                .foregroundStyle(event.running ? .primary : .secondary)
                .frame(minWidth: 44, alignment: .leading)
            VStack(alignment: .leading, spacing: 3) {
                Text(event.title)
                    .font(.body.weight(event.running ? .semibold : .regular))
                    .lineLimit(2)
                let detail = showChannel ? "\(event.channelName) · \(event.day)" : event.shortText
                if !detail.isEmpty {
                    Text(detail)
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                if event.running {
                    ProgressView(value: max(0, event.progress))
                        .tint(.secondary)
                        .scaleEffect(y: 0.6)
                }
            }
        }
    }
}

struct EventView: View {
    @EnvironmentObject private var core: TvCore
    let event: GuideEventItem

    private var channel: ChannelItem? { core.channel(event.channelIndex) }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text(event.channelName)
                    .font(.subheadline.weight(.semibold))
                    .foregroundStyle(.secondary)
                Text(event.title)
                    .font(.title2.weight(.bold))
                if !event.shortText.isEmpty {
                    Text(event.shortText)
                        .font(.headline)
                        .foregroundStyle(.secondary)
                }
                Text(facts)
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                if event.running {
                    ProgressView(value: max(0, event.progress))
                }
                if let channel, event.running, channel.playable {
                    Button {
                        core.play(channel)
                        core.presented = channel
                    } label: {
                        Label("Watch", systemImage: "play.fill")
                            .frame(maxWidth: .infinity)
                    }
                    .buttonStyle(.borderedProminent)
                    .controlSize(.large)
                    .padding(.vertical, 4)
                }
                if event.endMs > Date.now.timeIntervalSince1970 * 1000 {
                    if core.isPlanned(event) {
                        Label(event.running ? "Being recorded" : "Recording planned", systemImage: "record.circle")
                            .foregroundStyle(.red)
                            .font(.subheadline.weight(.semibold))
                    } else {
                        Button {
                            core.record(event)
                        } label: {
                            Label("Record", systemImage: "record.circle")
                                .frame(maxWidth: .infinity)
                        }
                        .buttonStyle(.bordered)
                        .tint(.red)
                        .controlSize(.large)
                    }
                }
                if !event.longText.isEmpty {
                    Text(event.longText)
                        .font(.body)
                        .textSelection(.enabled)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding()
        }
        .navigationBarTitleDisplayMode(.inline)
    }

    private var facts: String {
        var parts = ["\(event.day), \(event.timeText)", "\(event.minutes) min"]
        if !event.genre.isEmpty { parts.append(event.genre) }
        if event.age > 0 { parts.append("from \(event.age)") }
        return parts.joined(separator: " · ")
    }
}
