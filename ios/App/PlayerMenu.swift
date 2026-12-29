// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

/// A menu button that reports when it is open; SwiftUI's Menu doesn't.
struct PlayerMenu: View {
    struct Track {
        let title: String
        let on: Bool
        let select: () -> Void
    }

    let label: LocalizedStringResource
    let icon: String
    @Binding var isOpen: Bool
    let tracks: [Track]
    /// Shown as a disabled item.
    var note = ""

    var body: some View {
        Image(systemName: icon)
            .font(.body.weight(.semibold))
            .frame(width: 44, height: 44)
            .accessibilityHidden(true)
            .overlay { MenuButton(menu: self) }
    }
}

private struct MenuButton: UIViewRepresentable {
    let menu: PlayerMenu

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
        // Don't rebuild an open menu on every signal update.
        if isOpen.wrappedValue { return }
        var items: [UIMenuElement] = menu.tracks.map { track in
            UIAction(title: track.title, state: track.on ? .on : .off) { _ in track.select() }
        }
        if !menu.note.isEmpty {
            items.append(UIMenu(options: .displayInline, children: [
                UIAction(title: menu.note, image: UIImage(systemName: "antenna.radiowaves.left.and.right"),
                         attributes: .disabled) { _ in },
            ]))
        }
        button.menu = UIMenu(title: String(localized: menu.label), children: items)
    }

    // The track list can go away with its menu open, as on a channel change.
    static func dismantleUIView(_ button: Button, coordinator: ()) {
        let onOpen = button.onOpen
        DispatchQueue.main.async { onOpen?(false) }
    }
}
