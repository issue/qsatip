// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import AVFoundation
import os
import SwiftUI

extension Color {
    static let signalGood = Color(red: 0.18, green: 0.62, blue: 0.31)
    static let signalWeak = Color(red: 0.85, green: 0.54, blue: 0)
}

/// Points a satellite dish: shows how well one transponder comes in while
/// the dish is turned.
struct FinderView: View {
    @EnvironmentObject private var core: TvCore
    @Environment(\.scenePhase) private var scenePhase
    @AppStorage("finderSound") private var sound = true
    @State private var tone = Tone()

    @State private var input = 1
    @State private var satellite = 192
    @State private var transponders: [String] = []
    @State private var transponder = 0
    @State private var prepared = false

    private var finder: FinderItem { core.finder }

    var body: some View {
        Group {
            if finder.running {
                running
            } else {
                setup
            }
        }
        .navigationTitle("Signal Finder")
        .navigationBarTitleDisplayMode(.inline)
        .navigationBarBackButtonHidden(finder.running)
        .onAppear {
            guard !prepared else { return }
            prepared = true
            input = max(1, (core.antenna.firstIndex { $0 != nil } ?? 0) + 1)
            chooseInput()
        }
        .onDisappear {
            tone.stop()
            core.stopFinder()
        }
        .onChange(of: scenePhase) { _, phase in
            // Still on the screen while inactive, as under the control centre.
            if phase == .background { core.pauseFinder(true) }
            if phase == .active { core.pauseFinder(false) }
            updateTone()
        }
        .onChange(of: finder.level) { updateTone() }
        .onChange(of: finder.quality) { updateTone() }
        .onChange(of: finder.phase) { updateTone() }
        .onChange(of: sound) { updateTone() }
    }

    // MARK: Before

    private var setup: some View {
        Form {
            Section {
                Picker("Satellite", selection: $satellite) {
                    ForEach(core.satellitePositions) { p in
                        VStack(alignment: .leading) {
                            Text(p.name)
                            Text(p.satellites).font(.caption).foregroundStyle(.secondary)
                        }
                        .tag(p.orbital)
                    }
                }
                .pickerStyle(.navigationLink)
                Picker("Input", selection: $input) {
                    ForEach(1...max(1, core.antenna.count), id: \.self) { Text("Input \($0)").tag($0) }
                }
                Picker("Transponder", selection: $transponder) {
                    ForEach(Array(transponders.enumerated()), id: \.offset) { Text($1).tag($0) }
                }
                .pickerStyle(.navigationLink)
            } footer: {
                Text("Shows how well the dish receives this satellite while you turn it. TV stops meanwhile, and the screen stays on.\n\nThe phone needs Wi-Fi at the dish.")
            }
            Section {
                Button("Start") {
                    core.startFinder(input: input, orbital: satellite, transponder: transponder)
                }
                .disabled(transponders.isEmpty || core.currentServer == nil)
            }
        }
        .onChange(of: input) { chooseInput() }
        .onChange(of: satellite) { chooseSatellite() }
    }

    private func chooseInput() {
        if core.antenna.indices.contains(input - 1), let orbital = core.antenna[input - 1] { satellite = orbital }
        chooseSatellite()
    }

    private func chooseSatellite() {
        transponders = core.finderTransponders(satellite)
        transponder = 0
    }

    // MARK: While turning the dish

    private var running: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                Text("\(finder.satellite), input \(finder.input)").font(.headline)
                Text(finder.transponder).font(.subheadline).foregroundStyle(.secondary)

                value("Signal", finder.level, size: 104, height: 28, best: finder.best)
                    .padding(.top, 16)
                HStack {
                    if finder.best > 0 { Text("Best so far \(finder.best) %") }
                    Spacer()
                    Button("Reset") { core.resetFinderBest() }
                        .disabled(finder.best == 0)
                }
                .padding(.top, 8)
                value("Quality", finder.quality, size: 44, height: 14)
                    .padding(.top, 16)

                statusBox.padding(.top, 20)
                Button("Which satellite is this?") { core.checkSatellite() }
                    .disabled(finder.checking || finder.phase == "waiting")
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 20)
            }
            .padding(.horizontal, 20)
        }
        .toolbar {
            ToolbarItem(placement: .cancellationAction) {
                Button("Stop") { core.stopFinder() }
            }
            ToolbarItem(placement: .primaryAction) {
                Button { sound.toggle() } label: {
                    Image(systemName: sound ? "speaker.wave.2.fill" : "speaker.slash.fill")
                }
                .accessibilityLabel(sound ? "Turn the sound off" : "Turn the sound on")
            }
        }
    }

    /// Large, to read it at arm's length.
    private func value(_ name: LocalizedStringKey, _ percent: Int, size: CGFloat, height: CGFloat, best: Int = 0) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(name).font(.headline)
            Text(finder.reported ? "\(percent) %" : "–")
                .font(.system(size: size, weight: .medium))
                .monospacedDigit()
                .lineLimit(1)
                .minimumScaleFactor(0.5)
            GeometryReader { g in
                ZStack(alignment: .leading) {
                    Rectangle().fill(Color(.tertiarySystemFill))
                    Rectangle().fill(finder.phase == "found" ? Color.signalGood : Color.signalWeak)
                        .frame(width: g.size.width * Double(min(percent, 100)) / 100)
                    if best > 0 {
                        Rectangle().fill(Color.primary).frame(width: 4)
                            .offset(x: (g.size.width - 4) * Double(min(best, 100)) / 100)
                    }
                }
            }
            .frame(height: height)
            .clipShape(Capsule())
        }
    }

    private var statusBox: some View {
        let (back, front): (Color, Color) = switch finder.phase {
        case "found": (Color(red: 0.8, green: 0.93, blue: 0.83), Color(red: 0.04, green: 0.24, blue: 0.1))
        case "signal", "past", "checked", "other": (Color(red: 1, green: 0.89, blue: 0.72), Color(red: 0.29, green: 0.17, blue: 0))
        default: (Color(.secondarySystemFill), .primary)
        }
        return VStack(alignment: .leading, spacing: 4) {
            Text(finder.title).font(.title2.weight(.semibold))
            Text(finder.text)
            if finder.checking { ProgressView(value: finder.checkProgress).padding(.top, 6) }
        }
        .foregroundStyle(front)
        // The height stays, so that the button below doesn't move.
        .frame(maxWidth: .infinity, minHeight: 88, alignment: .topLeading)
        .padding(16)
        .background(back, in: RoundedRectangle(cornerRadius: 16))
    }

    private func updateTone() {
        guard finder.running, scenePhase != .background else { return tone.stop() }
        tone.set(level: finder.level, steady: finder.phase == "found",
                 on: sound && finder.reported && !finder.checking)
    }
}

/// Beeps higher and faster the better the signal is, without pauses once the
/// satellite is found.
private final class Tone {
    private struct Settings {
        var level = 0.0
        var steady = false
        var on = false
    }

    private let settings = OSAllocatedUnfairLock(initialState: Settings())
    private var engine: AVAudioEngine?

    /// level in percent.
    func set(level: Int, steady: Bool, on: Bool) {
        settings.withLock { $0 = Settings(level: Double(level), steady: steady, on: on) }
        if on && engine?.isRunning != true { start() }
    }

    func stop() {
        engine?.stop()
        engine = nil
    }

    private func start() {
        let engine = AVAudioEngine()
        let rate = engine.outputNode.outputFormat(forBus: 0).sampleRate
        guard rate > 0, let format = AVAudioFormat(standardFormatWithSampleRate: rate, channels: 1) else { return }
        let settings = settings
        var angle = 0.0
        var volume = 0.0
        var place = 0.0
        let source = AVAudioSourceNode(format: format) { _, _, count, list in
            let s = settings.withLock { $0 }
            let step = 2 * Double.pi * (200 + 9 * s.level) / rate
            let period = rate * (0.9 - 0.008 * s.level)
            let samples = UnsafeMutableAudioBufferListPointer(list)[0].mData!.assumingMemoryBound(to: Float.self)
            for i in 0..<Int(count) {
                let sounds = s.on && (s.steady || place < rate * 0.09)
                // Slow enough not to click.
                volume = min(1, max(0, volume + (sounds ? 0.005 : -0.005)))
                samples[i] = Float(sin(angle) * volume * 0.37)
                angle = (angle + step).truncatingRemainder(dividingBy: 2 * .pi)
                place += 1
                if place >= period { place = 0 }
            }
            return noErr
        }
        engine.attach(source)
        engine.connect(source, to: engine.mainMixerNode, format: format)
        do {
            try engine.start()
            self.engine = engine
        } catch {
            self.engine = nil
        }
    }
}
