// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

/// Choosing a channel's logo by hand from the collection.
struct LogoPickerView: View {
    @EnvironmentObject private var core: TvCore
    @Environment(\.dismiss) private var dismiss
    let channel: ChannelItem
    @State private var search = ""
    @State private var choice = ""
    @State private var items: [LogoChoiceItem] = []

    private let columns = [GridItem(.adaptive(minimum: 100), spacing: 12)]

    var body: some View {
        NavigationStack {
            ScrollView {
                if !core.logos.enabled {
                    Text("Logos are switched off in Settings.")
                        .foregroundStyle(.secondary)
                        .padding()
                }
                LazyVGrid(columns: columns, spacing: 12) {
                    ForEach(items) { item in
                        Button {
                            choose(item.path)
                        } label: {
                            VStack(spacing: 4) {
                                ZStack {
                                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                                        .fill(LogoTile.background)
                                    AsyncImage(url: URL(string: item.url)) { image in
                                        image.resizable().scaledToFit().padding(8)
                                    } placeholder: {
                                        ProgressView().tint(.white)
                                    }
                                }
                                .frame(height: 64)
                                .overlay {
                                    if choice == item.path {
                                        RoundedRectangle(cornerRadius: 10, style: .continuous)
                                            .strokeBorder(.tint, lineWidth: 3)
                                    }
                                }
                                Text(item.name)
                                    .font(.caption2)
                                    .lineLimit(1)
                                    .truncationMode(.middle)
                                    .foregroundStyle(.secondary)
                            }
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding()
                if items.isEmpty {
                    Text(emptyText)
                        .foregroundStyle(.secondary)
                        .multilineTextAlignment(.center)
                        .padding()
                }
            }
            .navigationTitle(channel.name)
            .navigationBarTitleDisplayMode(.inline)
            .searchable(text: $search, prompt: Text("Search all \(core.logos.count) logos"))
            .task(id: search) {
                // Wait for a pause in typing.
                if !search.isEmpty { try? await Task.sleep(for: .milliseconds(250)) }
                guard !Task.isCancelled else { return }
                items = search.count > 1 ? core.searchLogos(search) : core.logoCandidates(channel)
            }
            .onAppear { choice = core.channelLogo(channel) }
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { dismiss() }
                }
                ToolbarItem(placement: .bottomBar) {
                    Button {
                        choose("")
                    } label: {
                        Label("Automatic", systemImage: choice.isEmpty ? "checkmark" : "wand.and.stars")
                            .labelStyle(.titleAndIcon)
                    }
                }
                ToolbarItem(placement: .bottomBar) {
                    Button {
                        choose("none")
                    } label: {
                        Label("No Logo", systemImage: choice == "none" ? "checkmark" : "nosign")
                            .labelStyle(.titleAndIcon)
                    }
                }
            }
        }
    }

    private var emptyText: String {
        if core.logos.ready { return String(localized: "Nothing found. Search by name above.") }
        return core.logos.status.isEmpty ? String(localized: "The logo list is not loaded.") : core.logos.status
    }

    private func choose(_ path: String) {
        core.setChannelLogo(channel, path)
        dismiss()
    }
}

enum LogoTile {
    /// The collection's logos are made for a dark background.
    static let background = Color(white: 0.13)
}
