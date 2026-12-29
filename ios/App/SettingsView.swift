// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QSatipCore
import SwiftUI

struct SettingsView: View {
    @EnvironmentObject private var core: TvCore
    @State private var address = ""
    @State private var scanning = false
    @State private var detailedLog = qsatip.detailedLog()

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
                if !core.manualServers.isEmpty {
                    Section("Added by Hand") {
                        ForEach(core.manualServers, id: \.self) { address in
                            Text(address)
                                .lineLimit(1)
                                .truncationMode(.middle)
                        }
                        .onDelete { rows in
                            rows.map { core.manualServers[$0] }.forEach(core.removeManualServer)
                        }
                    }
                }

                if let server = core.currentServer {
                    Section {
                        Button("Search for Channels") { scanning = true }
                        if core.scan.systems.contains("dvbs") {
                            NavigationLink("Signal Finder") { FinderView() }
                        }
                    } header: {
                        Text("Channels")
                    } footer: {
                        Text("Searches with the tuners of \(server.name). Stops what plays.")
                    }
                }

                if core.channelOrder != 0 {
                    Section {
                        Picker("Channel Order", selection: $core.channelOrder) {
                            Text("My Order").tag(1)
                            Text("Server's Order").tag(2)
                        }
                    } footer: {
                        Text("Used when you reload the channel list.")
                    }
                }

                Section {
                    Stepper("Start \(core.padBefore) min early", value: $core.padBefore, in: 0...30)
                    Stepper("End \(core.padAfter) min late", value: $core.padAfter, in: 0...60)
                } header: {
                    Text("Recording")
                } footer: {
                    Text("For programmes planned in the Guide, as broadcasts rarely keep to the minute.")
                }

                Section {
                    Toggle("Channel Logos", isOn: Binding(get: { core.logos.enabled },
                                                          set: { core.setLogosEnabled($0) }))
                    if core.logos.enabled {
                        HStack {
                            Text(logoStatus)
                                .font(.footnote)
                                .foregroundStyle(.secondary)
                            Spacer()
                            Button("Reload") { core.reloadLogos() }
                        }
                        if core.logos.ready {
                            Picker("Logos of", selection: Binding(get: { core.logos.country },
                                                                  set: { core.setLogoCountry($0) })) {
                                Text(automaticLabel).tag("")
                                ForEach(core.logoCountries()) { Text($0.name).tag($0.code) }
                            }
                            .pickerStyle(.navigationLink)
                        }
                    }
                } footer: {
                    Text("Logos come from the [tv-logos](https://github.com/tv-logo/tv-logos) collection, free for personal use, and are saved on this device. They are trademarks of their channels. Touch and hold a channel to choose another logo.")
                }

                Section {
                    Picker("Receive via", selection: $core.transport) {
                        Text("RTP over UDP").tag(0)
                        Text("RTP over TCP").tag(1)
                        Text("HTTP").tag(2)
                    }
                } header: {
                    Text("Advanced")
                } footer: {
                    Text("TCP and HTTP get through networks that drop UDP, but react later to a weak signal. Applies from the next channel.")
                }

                Section {
                    Picker("Timeshift", selection: $core.timeshiftMinutes) {
                        Text("Off").tag(0)
                        Text("15 min").tag(15)
                        Text("30 min").tag(30)
                        Text("60 min").tag(60)
                    }
                } footer: {
                    Text("Keeps the last minutes of live TV on the device, so you can pause and go back. Takes up to about 120 MB a minute, never more than a quarter of the free space. Applies from the next channel.")
                }

                Section {
                    NavigationLink("Log") { LogView() }
                    Toggle("Detailed log", isOn: $detailedLog)
                        .onChange(of: detailedLog) { _, on in qsatip.setDetailedLog(on) }
                } footer: {
                    Text("What the app did, to send along when something goes wrong. Turn on the detailed log only when asked for it.")
                }

                Section("About") {
                    LabeledContent("Version", value: Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "")
                    LabeledContent("License", value: "GPL-3.0-or-later")
                    NavigationLink("Licenses") { LicensesView() }
                    Link("github.com/issue/qsatip", destination: URL(string: "https://github.com/issue/qsatip")!)
                    Text("© 2026 Baris Altuncay")
                        .foregroundStyle(.secondary)
                }
            }
            .navigationTitle("Settings")
            .sheet(isPresented: $scanning) { ScanView().environmentObject(core) }
        }
    }

    private var automaticLabel: String {
        let name = core.logos.automaticCountryName
        return name.isEmpty ? String(localized: "Automatic") : String(localized: "Automatic (\(name))")
    }

    private var logoStatus: String {
        if !core.logos.status.isEmpty { return core.logos.status }
        return core.logos.ready ? String(localized: "\(core.logos.count) logos in the list") : ""
    }

    private func add() {
        let text = address.trimmingCharacters(in: .whitespaces)
        guard !text.isEmpty else { return }
        core.addServer(text)
        address = ""
    }
}
