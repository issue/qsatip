// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

/// A button of the player with a menu to choose a track from. SwiftUI's Menu
/// doesn't tell when it is open, and the controls must not hide then.
struct TrackMenu: View {
    struct Track {
        let id: Int
        let title: String
    }

    let label: LocalizedStringResource
    let icon: String
    let tracks: [Track]
    let selected: Int
    @Binding var isOpen: Bool
    let select: (Int) -> Void

    var body: some View {
        Button {} label: {
            Image(systemName: icon)
                .font(.title2)
                .frame(width: 56, height: 56)
        }
        .glassButton()
        .accessibilityHidden(true)
        .overlay { MenuButton(menu: self) }
    }
}

private struct MenuButton: UIViewRepresentable {
    let menu: TrackMenu

    final class Button: UIButton {
        var onOpen: ((Bool) -> Void)?

        override func contextMenuInteraction(_ interaction: UIContextMenuInteraction,
                                             willDisplayMenuFor configuration: UIContextMenuConfiguration,
                                             animator: UIContextMenuInteractionAnimating?) {
            super.contextMenuInteraction(interaction, willDisplayMenuFor: configuration, animator: animator)
            onOpen?(true)
        }

        override func contextMenuInteraction(_ interaction: UIContextMenuInteraction,
                                             willEndFor configuration: UIContextMenuConfiguration,
                                             animator: UIContextMenuInteractionAnimating?) {
            super.contextMenuInteraction(interaction, willEndFor: configuration, animator: animator)
            onOpen?(false)
        }
    }

    func makeUIView(context: Context) -> Button {
        let button = Button()
        button.showsMenuAsPrimaryAction = true
        button.accessibilityLabel = String(localized: menu.label)
        return button
    }

    func updateUIView(_ button: Button, context: Context) {
        let isOpen = menu.$isOpen
        button.onOpen = { isOpen.wrappedValue = $0 }
        let select = menu.select
        button.menu = UIMenu(title: String(localized: menu.label), options: .singleSelection,
                             children: menu.tracks.map { track in
            UIAction(title: track.title, state: track.id == menu.selected ? .on : .off) { _ in select(track.id) }
        })
    }

    // The track list can go away with its menu open, as on a channel change.
    static func dismantleUIView(_ button: Button, coordinator: ()) {
        let onOpen = button.onOpen
        DispatchQueue.main.async { onOpen?(false) }
    }
}
