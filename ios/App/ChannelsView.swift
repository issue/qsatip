// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

struct ChannelsView: View {
    @EnvironmentObject private var core: TvCore
    @Binding var playing: ChannelItem?
    @State private var search = ""
    @State private var scanning = Demo.on && Demo.screen == "scan"
    @State private var editMode = EditMode.inactive

    // Text prompts: renaming a channel, naming a new list, renaming a list.
    @State private var renaming: ChannelItem?
    @State private var newListFor: ChannelItem?
    @State private var addingList = false
    @State private var renamingList = false
    @State private var text = ""
    @State private var deleting: ChannelItem?
    @State private var deletingList = false
    @State private var choosingLogo: ChannelItem?
    @State private var askingOrder = false

    private var editing: Bool { editMode.isEditing }
    /// The favourites list shown, if one is.
    private var shownList: Int? {
        let list = core.channelView - TvCore.firstFavouriteView
        return list >= 0 && list < core.favouriteLists.count ? list : nil
    }

    var body: some View {
        NavigationStack {
            Group {
                if core.servers.isEmpty {
                    ContentUnavailableView(
                        "No servers found",
                        systemImage: "antenna.radiowaves.left.and.right",
                        description: Text("Searching the network. You can also add a server by address in Settings."))
                } else if core.channels.isEmpty && search.isEmpty && core.channelView == 0 {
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
                } else if core.channels.isEmpty && search.isEmpty && shownList != nil {
                    ContentUnavailableView(
                        "No channels in this list",
                        systemImage: "star",
                        description: Text("Add channels with a swipe to the right, or by touching and holding a channel."))
                } else {
                    list
                }
            }
            .sheet(isPresented: $scanning) { ScanView().environmentObject(core) }
            .sheet(item: $choosingLogo) { LogoPickerView(channel: $0).environmentObject(core) }
            .navigationTitle(title)
            .navigationBarTitleDisplayMode(.inline)
            .searchable(text: $search, prompt: "Search channels")
            .onChange(of: search) { core.setFilter(search) }
            .environment(\.editMode, $editMode)
            .onChange(of: editMode) { core.setEditing(editing) }
            .toolbar { toolbar }
            .alert("Rename Channel", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } })) {
                TextField("Name", text: $text)
                Button("Rename") {
                    if let channel = renaming { core.rename(channel, to: text) }
                }
                Button("Cancel", role: .cancel) {}
            } message: {
                if let channel = renaming, channel.renamed {
                    Text("The server calls it “\(channel.originalName)”. An empty name brings that back.")
                }
            }
            .alert("New Favourites List", isPresented: Binding(get: { addingList || newListFor != nil },
                                                               set: { if !$0 { addingList = false; newListFor = nil } })) {
                TextField("Name", text: $text)
                Button("Add") {
                    let list = core.addFavouriteList(text)
                    if let channel = newListFor { core.setFavourite(channel, list: list, true) }
                }
                Button("Cancel", role: .cancel) {}
            }
            .alert("Rename List", isPresented: $renamingList) {
                TextField("Name", text: $text)
                Button("Rename") {
                    if let list = shownList { core.renameFavouriteList(list, to: text) }
                }
                Button("Cancel", role: .cancel) {}
            }
            .alert("Load the Server's Channel List", isPresented: $askingOrder) {
                Button("Keep My Order") { load(order: 1) }
                Button("Use the Server's Order") { load(order: 2) }
                Button("Cancel", role: .cancel) {}
            } message: {
                Text("Keep your channel order, or use the order of the server's list? You can change this in the settings.")
            }
            .confirmationDialog("Delete “\(deleting?.name ?? "")” from the channel list?",
                                isPresented: Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } }),
                                titleVisibility: .visible) {
                Button("Delete Channel", role: .destructive) {
                    if let channel = deleting { core.remove(channel) }
                }
            } message: {
                Text("A channel search or the server's list brings it back. To keep it out of sight, hide it instead.")
            }
            .confirmationDialog("Delete the list “\(shownList.map { core.favouriteLists[$0] } ?? "")”?",
                                isPresented: $deletingList, titleVisibility: .visible) {
                Button("Delete List", role: .destructive) {
                    if let list = shownList {
                        core.setChannelView(0)
                        core.removeFavouriteList(list)
                    }
                }
            } message: {
                Text("The channels stay in the channel list.")
            }
        }
    }

    private func load(order: Int) {
        core.channelOrder = order
        Task { await core.importServerList() }
    }

    private var title: String {
        if core.channelView > 0 && core.channelView < core.channelViews.count {
            return core.channelViews[core.channelView]
        }
        return core.currentServer?.name ?? String(localized: "Channels")
    }

    private var list: some View {
        List {
            ForEach(core.channels) { channel in
                row(channel)
            }
            .onMove(perform: editing && core.canReorder ? { core.moveChannels(from: $0, to: $1) } : nil)
        }
        .listStyle(.plain)
        .refreshable {
            if core.askForOrder {
                askingOrder = true
            } else {
                await core.importServerList()
            }
        }
    }

    @ViewBuilder private func row(_ channel: ChannelItem) -> some View {
        let current = channel.id == core.status.currentChannel
        Group {
            if editing {
                ChannelRow(channel: channel, current: current)
            } else {
                Button {
                    core.play(channel)
                    playing = channel
                } label: {
                    ChannelRow(channel: channel, current: current)
                }
                .disabled(!channel.playable)
            }
        }
        .swipeActions(edge: .leading) {
            favouriteButton(channel)
        }
        .swipeActions(edge: .trailing) {
            Button {
                core.setHidden(channel, !channel.hidden)
            } label: {
                Label(channel.hidden ? "Show" : "Hide", systemImage: channel.hidden ? "eye" : "eye.slash")
            }
            .tint(.gray)
        }
        .contextMenu { menu(channel) }
    }

    /// In a favourites list it takes the channel out; elsewhere it adds it to
    /// the first list, made when there is none.
    @ViewBuilder private func favouriteButton(_ channel: ChannelItem) -> some View {
        if let list = shownList {
            Button {
                core.setFavourite(channel, list: list, false)
            } label: {
                Label("Remove", systemImage: "star.slash")
            }
            .tint(.orange)
        } else {
            let on = channel.favouriteLists.contains(0)
            Button {
                if core.favouriteLists.isEmpty {
                    let list = core.addFavouriteList(String(localized: "Favourites"))
                    core.setFavourite(channel, list: list, true)
                } else {
                    core.setFavourite(channel, list: 0, !on)
                }
            } label: {
                Label(on ? "Unfavourite" : "Favourite", systemImage: on ? "star.slash" : "star")
            }
            .tint(.yellow)
        }
    }

    @ViewBuilder private func menu(_ channel: ChannelItem) -> some View {
        Section("Favourites") {
            ForEach(Array(core.favouriteLists.enumerated()), id: \.offset) { list, name in
                let on = channel.favouriteLists.contains(list)
                Button {
                    core.setFavourite(channel, list: list, !on)
                } label: {
                    if on {
                        Label(name, systemImage: "checkmark")
                    } else {
                        Text(name)
                    }
                }
            }
            Button {
                text = ""
                newListFor = channel
            } label: {
                Label("New List…", systemImage: "plus")
            }
        }
        Button {
            text = channel.name
            renaming = channel
        } label: {
            Label("Rename…", systemImage: "pencil")
        }
        if core.logos.enabled {
            Button {
                choosingLogo = channel
            } label: {
                Label("Choose Logo…", systemImage: "photo")
            }
        }
        Button {
            core.setHidden(channel, !channel.hidden)
        } label: {
            Label(channel.hidden ? "Show" : "Hide", systemImage: channel.hidden ? "eye" : "eye.slash")
        }
        Button(role: .destructive) {
            deleting = channel
        } label: {
            Label("Delete…", systemImage: "trash")
        }
    }

    @ToolbarContentBuilder private var toolbar: some ToolbarContent {
        ToolbarItem(placement: .topBarLeading) {
            Menu {
                Picker("View", selection: Binding(get: { core.channelView }, set: { core.setChannelView($0) })) {
                    ForEach(Array(core.channelViews.enumerated()), id: \.offset) { view, name in
                        Label(name, systemImage: Self.icon(view)).tag(view)
                    }
                }
                Divider()
                Button {
                    text = ""
                    addingList = true
                } label: {
                    Label("New Favourites List…", systemImage: "plus")
                }
                if shownList != nil {
                    Button {
                        text = core.channelViews[core.channelView]
                        renamingList = true
                    } label: {
                        Label("Rename List…", systemImage: "pencil")
                    }
                    Button(role: .destructive) {
                        deletingList = true
                    } label: {
                        Label("Delete List…", systemImage: "trash")
                    }
                }
            } label: {
                Image(systemName: "line.3.horizontal.decrease.circle")
            }
        }
        if editing {
            ToolbarItem(placement: .topBarTrailing) {
                Menu {
                    Button("Sort by Name") { core.sortByName() }
                    Button("Sort by Number") { core.sortByNumber() }
                } label: {
                    Image(systemName: "arrow.up.arrow.down")
                }
                .disabled(shownList != nil)
            }
        } else if core.servers.count > 1 {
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
        if !core.channels.isEmpty || editing {
            ToolbarItem(placement: .topBarTrailing) {
                Button(editing ? "Done" : "Edit") {
                    withAnimation { editMode = editing ? .inactive : .active }
                }
                .fontWeight(editing ? .semibold : .regular)
            }
        }
    }

    private static func icon(_ view: Int) -> String {
        switch view {
        case 0: return "list.bullet"
        case 1: return "tv"
        case 2: return "radio"
        default: return "star"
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
                    if channel.favourite {
                        Image(systemName: "star.fill").font(.caption2).foregroundStyle(.yellow)
                    }
                    if channel.hidden {
                        Image(systemName: "eye.slash").font(.caption2).foregroundStyle(.secondary)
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
                        .frame(maxWidth: 320)
                }
            }
            Spacer(minLength: 0)
            if channel.number > 0 {
                Text("\(channel.number)")
                    .font(.footnote.monospacedDigit())
                    .foregroundStyle(.tertiary)
            }
        }
        .contentShape(Rectangle())
        .foregroundStyle(.primary)
        .opacity(channel.hidden ? 0.5 : 1)
    }
}

struct ChannelBadge: View {
    let channel: ChannelItem

    var body: some View {
        ZStack {
            if let logo = channel.logo, let image = Self.image(logo.path) {
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .fill(LogoTile.background)
                Image(uiImage: image)
                    .resizable()
                    .scaledToFit()
                    .padding(4)
            } else {
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .fill(color.gradient)
                initials
            }
        }
        .frame(width: 48, height: 36)
    }

    private static let images = NSCache<NSString, UIImage>()

    private static func image(_ path: String) -> UIImage? {
        if let image = images.object(forKey: path as NSString) { return image }
        guard let image = UIImage(contentsOfFile: path) else { return nil }
        images.setObject(image, forKey: path as NSString)
        return image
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
