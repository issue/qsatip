// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QSatipCore
import SwiftUI

/// The channel search on the current server, as a sheet.
struct ScanView: View {
    @EnvironmentObject private var core: TvCore
    @Environment(\.dismiss) private var dismiss

    @State private var system = ""
    @State private var country = ""
    @State private var region = ""
    @State private var vhf = false
    @State private var cableFrequency = ""
    @State private var cableSymbolRate = "6900"
    @State private var cableModulation = "256qam"
    @State private var input = 1
    @State private var ownTransponder = false
    @State private var satFrequency = ""
    @State private var satPolarization = "h"
    @State private var satSymbolRate = "22000"

    private var idle: Bool { !core.scan.running && !core.scan.hasResult }

    var body: some View {
        NavigationStack {
            Group {
                if idle {
                    settings
                } else {
                    progress
                }
            }
            .navigationTitle("Search for Channels")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { toolbar }
            .navigationDestination(for: String.self) { _ in AntennaView() }
        }
        // Swiping down would leave a search running or a result unsaved.
        .interactiveDismissDisabled(!idle)
        .onAppear {
            if system.isEmpty || !core.scan.systems.contains(system) {
                system = core.scan.systems.first ?? ""
            }
            resetCountry()
            input = max(1, (core.antenna.firstIndex { $0 != nil } ?? 0) + 1)
        }
        .onChange(of: system) { resetCountry() }
    }

    // MARK: Before the search

    private var settings: some View {
        Form {
            if core.scan.systems.isEmpty {
                Section {
                    Text("The server does not say which tuners it has.")
                        .foregroundStyle(.secondary)
                }
            } else {
                Section {
                    Picker("Reception", selection: $system) {
                        ForEach(core.scan.systems, id: \.self) { s in
                            Text(Self.systemName(s)).tag(s)
                        }
                    }
                }
                switch system {
                case "dvbt": terrestrial
                case "dvbc": cable
                case "dvbs": satellite
                default: EmptyView()
                }
            }
            if !core.scan.status.isEmpty {
                Section {
                    Text(core.scan.status).foregroundStyle(.secondary)
                }
            }
            if !core.channels.isEmpty {
                Section {
                } footer: {
                    Text("Saving keeps your order, names and favourites for channels already in the list. New channels go to the end.")
                }
            }
        }
    }

    private var countries: [ScanChoiceItem] { core.scanCountries(system) }
    private var regions: [ScanChoiceItem] { country.isEmpty ? [] : core.scanRegions(system, country: country) }

    private func resetCountry() {
        guard system == "dvbt" || system == "dvbc" else { return }
        let preferred = core.scanDefaultCountry(system)
        country = countries.contains { $0.value == preferred } ? preferred : ""
        region = regions.first?.value ?? ""
    }

    @ViewBuilder private var countryPickers: some View {
        Picker("Country", selection: $country) {
            Text(system == "dvbc" ? "Other: enter a frequency" : "Any: search all channels").tag("")
            ForEach(countries) { Text($0.name).tag($0.value) }
        }
        .onChange(of: country) { region = regions.first?.value ?? "" }
        if !country.isEmpty {
            Picker(system == "dvbc" ? "Provider" : "Region", selection: $region) {
                ForEach(regions) { Text($0.name).tag($0.value) }
            }
        }
    }

    private var terrestrial: some View {
        Section {
            countryPickers
            if country.isEmpty {
                Toggle("Include VHF (band III)", isOn: $vhf)
            }
        } footer: {
            Text(country.isEmpty
                 ? "Tries every channel of the UHF band, and of VHF if switched on."
                 : "Starts from the known frequencies of the region. The data can be old; if nothing turns up, search all channels instead.")
        }
    }

    private var cable: some View {
        Section {
            countryPickers
            if country.isEmpty {
                LabeledContent("Frequency") {
                    TextField("e.g. 346", text: $cableFrequency)
                        .keyboardType(.decimalPad)
                        .multilineTextAlignment(.trailing)
                    Text("MHz").foregroundStyle(.secondary)
                }
                LabeledContent("Symbol rate") {
                    TextField("6900", text: $cableSymbolRate)
                        .keyboardType(.numberPad)
                        .multilineTextAlignment(.trailing)
                    Text("kSym/s").foregroundStyle(.secondary)
                }
                Picker("Modulation", selection: $cableModulation) {
                    ForEach(["256qam", "128qam", "64qam"], id: \.self) { Text($0.uppercased()).tag($0) }
                }
            }
        } footer: {
            Text(country.isEmpty
                 ? "With a frequency, the search follows the network from there. Without one it tries every channel, which takes long."
                 : "Starts from the known frequencies of the provider.")
        }
    }

    private var satellite: some View {
        Section {
            Picker("Input", selection: $input) {
                ForEach(Array(core.antenna.enumerated()), id: \.offset) { i, orbital in
                    Text("\(i + 1): \(orbital.map(core.positionName) ?? String(localized: "not set"))").tag(i + 1)
                }
            }
            NavigationLink("Antenna", value: "antenna")
            Toggle("From a transponder I enter", isOn: $ownTransponder)
            if ownTransponder {
                LabeledContent("Frequency") {
                    TextField("11494", text: $satFrequency)
                        .keyboardType(.decimalPad)
                        .multilineTextAlignment(.trailing)
                    Text("MHz").foregroundStyle(.secondary)
                }
                Picker("Polarisation", selection: $satPolarization) {
                    Text("Horizontal").tag("h")
                    Text("Vertical").tag("v")
                }
                LabeledContent("Symbol rate") {
                    TextField("22000", text: $satSymbolRate)
                        .keyboardType(.numberPad)
                        .multilineTextAlignment(.trailing)
                    Text("kSym/s").foregroundStyle(.secondary)
                }
            }
        } footer: {
            Text(ownTransponder
                 ? "One known transponder is enough: the search follows the network from there."
                 : "Starts from the known transponders of the satellite and follows the network.")
        }
    }

    private var canStart: Bool {
        switch system {
        case "dvbt": return country.isEmpty || !region.isEmpty
        case "dvbc": return !country.isEmpty ? !region.isEmpty : Int(cableSymbolRate) != nil
        case "dvbs":
            let set = core.antenna.indices.contains(input - 1) && core.antenna[input - 1] != nil
            return ownTransponder ? Double(satFrequency) != nil && Int(satSymbolRate) != nil : set
        default: return false
        }
    }

    private func start() {
        var o = qsatip.ScanOptions()
        o.system = std.string(system)
        switch system {
        case "dvbt":
            o.region = std.string(country.isEmpty ? "" : region)
            o.vhf = vhf
        case "dvbc":
            if country.isEmpty {
                o.frequency = Double(cableFrequency.replacingOccurrences(of: ",", with: ".")) ?? 0
                o.symbolRate = Int32(cableSymbolRate) ?? 6900
                o.modulation = std.string(cableModulation)
            } else {
                o.region = std.string(region)
            }
        case "dvbs":
            o.src = Int32(input)
            if ownTransponder {
                o.frequency = Double(satFrequency.replacingOccurrences(of: ",", with: ".")) ?? 0
                o.polarization = std.string(satPolarization)
                o.symbolRate = Int32(satSymbolRate) ?? 22000
            }
        default:
            return
        }
        core.startScan(o)
    }

    // MARK: During and after

    private var progress: some View {
        List {
            Section {
                VStack(alignment: .leading, spacing: 8) {
                    if core.scan.running && core.scan.progress == 0 {
                        ProgressView()
                    } else {
                        ProgressView(value: core.scan.progress)
                    }
                    Text(core.scan.status)
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                    if core.scan.running {
                        let reported = core.scan.signalLevel > 0 || core.scan.signalQuality > 0
                        SignalBar(name: "Signal", percent: core.scan.signalLevel, locked: core.scan.locked, reported: reported)
                        SignalBar(name: "Quality", percent: core.scan.signalQuality, locked: core.scan.locked, reported: reported)
                    }
                    Text("\(core.scan.tvCount) TV, \(core.scan.radioCount) radio on \(core.scan.transponderCount) transponders")
                        .font(.headline)
                }
                .padding(.vertical, 4)
            } footer: {
                if core.scan.running {
                    Text(core.scanInBackground ? "You can use other apps meanwhile."
                                               : "Keep QSatIP open until the search is done.")
                }
            }
            Section {
                ForEach(Array(core.scan.found.enumerated()), id: \.offset) { _, name in
                    Text(name)
                }
            }
        }
    }

    @ToolbarContentBuilder private var toolbar: some ToolbarContent {
        if idle {
            ToolbarItem(placement: .cancellationAction) {
                Button("Close") { dismiss() }
            }
            ToolbarItem(placement: .confirmationAction) {
                Button("Start", action: start)
                    .disabled(!canStart)
            }
        } else if core.scan.running {
            ToolbarItem(placement: .cancellationAction) {
                Button("Stop") { core.cancelScan() }
            }
        } else {
            ToolbarItem(placement: .cancellationAction) {
                Button("Discard", role: .destructive) {
                    core.discardScan()
                    dismiss()
                }
            }
            ToolbarItem(placement: .confirmationAction) {
                Button("Save \(core.scan.tvCount + core.scan.radioCount)") {
                    core.saveScan()
                    dismiss()
                }
                .disabled(core.scan.tvCount + core.scan.radioCount == 0)
            }
        }
    }

    static func systemName(_ system: String) -> String {
        switch system {
        case "dvbt": return String(localized: "Terrestrial (DVB-T/T2)")
        case "dvbc": return String(localized: "Cable (DVB-C)")
        case "dvbs": return String(localized: "Satellite (DVB-S/S2)")
        default: return system
        }
    }
}

/// Green once the tuner has locked.
private struct SignalBar: View {
    let name: LocalizedStringKey
    let percent: Int
    let locked: Bool
    let reported: Bool

    var body: some View {
        HStack {
            Text(name).frame(width: 64, alignment: .leading)
            ProgressView(value: Double(min(percent, 100)), total: 100)
                .tint(locked ? Color.signalGood : Color.signalWeak)
            Text(reported ? "\(percent) %" : "–")
                .monospacedDigit()
                .frame(width: 56, alignment: .trailing)
        }
        .font(.subheadline)
    }
}

/// Which satellite each input (src) of the server receives. What an input
/// means (DiSEqC, Unicable, a rotor position) is set up on the server.
struct AntennaView: View {
    @EnvironmentObject private var core: TvCore

    var body: some View {
        Form {
            Section {
                ForEach(Array(core.antenna.enumerated()), id: \.offset) { i, orbital in
                    Picker("Input \(i + 1)", selection: Binding(
                        get: { orbital },
                        set: { core.setAntenna(src: i + 1, orbital: $0) })) {
                        Text("Not used").tag(Int?.none)
                        ForEach(core.satellitePositions) { p in
                            VStack(alignment: .leading) {
                                Text(p.name)
                                Text(p.satellites).font(.caption).foregroundStyle(.secondary)
                            }
                            .tag(Int?.some(p.orbital))
                        }
                    }
                    .pickerStyle(.navigationLink)
                    .disabled(core.scan.running)
                }
            } footer: {
                Text("What each input means is set up on the server: DiSEqC, Unicable, a rotor position. Usually inputs 1 to 4 are DiSEqC A to D, and with a single LNB only input 1 is used.")
            }

            Section {
                Button("Add Input") { core.setInputCount(core.antenna.count + 1) }
                    .disabled(core.scan.running || core.antenna.count >= 255)
                Button("Remove Last Input", role: .destructive) { core.setInputCount(core.antenna.count - 1) }
                    .disabled(core.scan.running || core.antenna.count <= 1)
            }

            Section {
                if core.scan.detecting {
                    VStack(alignment: .leading, spacing: 6) {
                        ProgressView(value: core.scan.progress)
                        Text(core.scan.status)
                            .font(.footnote)
                            .foregroundStyle(.secondary)
                    }
                    Button("Stop") { core.cancelScan() }
                } else {
                    Button("Detect Satellites") { core.detectSatellites() }
                        .disabled(core.scan.running)
                    if !core.scan.status.isEmpty && !core.scan.running {
                        Text(core.scan.status)
                            .font(.footnote)
                            .foregroundStyle(.secondary)
                    }
                }
            } footer: {
                Text("Tries each input and sets the satellite it receives.")
            }

            Section {
                NavigationLink("Signal Finder") { FinderView() }
                    .disabled(core.scan.running)
            } footer: {
                Text("Helps to point the dish.")
            }
        }
        .navigationTitle("Antenna")
        .navigationBarTitleDisplayMode(.inline)
    }
}
