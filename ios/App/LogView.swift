// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QSatipCore
import SwiftUI

/// What the core logged, to send along with a bug report.
struct LogView: View {
    @State private var text = ""

    var body: some View {
        ScrollViewReader { proxy in
            ScrollView {
                Text(text.isEmpty ? "Nothing logged yet." : text)
                    .font(.caption2.monospaced())
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding()
                Color.clear.frame(height: 1).id("end")
            }
            .onAppear {
                load()
                proxy.scrollTo("end", anchor: .bottom)
            }
            .refreshable { load() }
        }
        .navigationTitle("Log")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItemGroup(placement: .topBarTrailing) {
                Button("Clear", systemImage: "trash") {
                    qsatip.clearLog()
                    load()
                }
                ShareLink(item: text, subject: Text("qsatip log")) {
                    Label("Share", systemImage: "square.and.arrow.up")
                }
                .disabled(text.isEmpty)
            }
        }
    }

    private func load() {
        text = String(qsatip.logText())
    }
}
