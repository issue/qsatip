// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

struct SettingsView: View {
    @EnvironmentObject private var core: TvCore
    @State private var address = ""

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    ForEach(core.servers) { server in
                        Button {
                            core.selectServer(server)
                        } label: {
                            HStack {
                                VStack(alignment: .leading, spacing: 2) {
                                    Text(server.name).foregroundStyle(.primary)
                                    Text(server.tuners.isEmpty ? server.host : "\(server.host) · \(server.tuners)")
                                        .font(.footnote)
                                        .foregroundStyle(.secondary)
                                }
                                Spacer()
                                if server.id == core.status.currentServer {
                                    Image(systemName: "checkmark").foregroundStyle(.tint)
                                }
                            }
                        }
                    }
                    HStack {
                        TextField("IP address or URL of desc.xml", text: $address)
                            .textInputAutocapitalization(.never)
                            .autocorrectionDisabled()
                            .keyboardType(.URL)
                            .onSubmit(add)
                        Button("Add", action: add)
                            .disabled(address.trimmingCharacters(in: .whitespaces).isEmpty)
                    }
                } header: {
                    Text("Servers")
                } footer: {
                    Text("Servers on the network are found by themselves. Others can be added by address.")
                }

                Section {
                    Picker("Receive via", selection: $core.transport) {
                        Text("RTP over UDP").tag(0)
                        Text("RTP over TCP").tag(1)
                        Text("HTTP").tag(2)
                    }
                } header: {
                    Text("Streaming")
                } footer: {
                    Text("TCP and HTTP get through networks that drop UDP, but react later to a weak signal. Applies from the next channel.")
                }

                Section("About") {
                    LabeledContent("Version", value: Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "")
                    LabeledContent("License", value: "GPL-3.0-or-later")
                    Link("github.com/issue/qsatip", destination: URL(string: "https://github.com/issue/qsatip")!)
                    Text("© 2026 Baris Altuncay")
                        .foregroundStyle(.secondary)
                }
            }
            .navigationTitle("Settings")
        }
    }

    private func add() {
        let text = address.trimmingCharacters(in: .whitespaces)
        guard !text.isEmpty else { return }
        core.addServer(text)
        address = ""
    }
}

// Not built yet: the programme guide and recordings need more of the core in
// the bridge.
struct GuideView: View {
    var body: some View {
        NavigationStack {
            ContentUnavailableView("Programme guide", systemImage: "calendar",
                                   description: Text("Not in the iOS app yet."))
                .navigationTitle("Guide")
        }
    }
}

struct RecordingsView: View {
    var body: some View {
        NavigationStack {
            ContentUnavailableView("Recordings", systemImage: "record.circle",
                                   description: Text("Not in the iOS app yet."))
                .navigationTitle("Recordings")
        }
    }
}
