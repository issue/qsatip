// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

/// Invented channels, programmes and recordings for the App Store
/// screenshots. Only a start with -demo shows them; see ios/screenshots.sh.
enum Demo {
    static let on = ProcessInfo.processInfo.arguments.contains("-demo")

    /// The screen to open: channels, player, guide, recordings or scan.
    static let screen: String = {
        let args = ProcessInfo.processInfo.arguments
        guard let i = args.firstIndex(of: "-demoScreen"), i + 1 < args.count else { return "channels" }
        return args[i + 1]
    }()

    private struct Programme {
        let title: String
        let text: String
        let minutes: Int
        let genre: String
    }

    private static let names: [(name: String, hd: Bool, radio: Bool)] = [
        ("Fjordline TV", true, false), ("Harbour One", true, false), ("Meridian News", true, false),
        ("Sprint Sport", true, false), ("Kino Nord", true, false), ("Terra Docs", true, false),
        ("Kids Island", false, false), ("Lumen", true, false), ("Metro 24", false, false),
        ("Bergwelt", true, false), ("Atelier", false, false), ("Alpine Radio", false, true),
        ("Coast FM", false, true), ("Classic Hall", false, true),
    ]

    private static let schedules: [[Programme]] = [
        [Programme(title: "Above the Tree Line", text: "A year with the shepherds of the high valleys.", minutes: 45, genre: "Documentary"),
         Programme(title: "Evening Report", text: "News, weather and the day's stories.", minutes: 30, genre: "News"),
         Programme(title: "The Lighthouse Keeper", text: "Drama in six parts. Part three: the storm.", minutes: 90, genre: "Drama"),
         Programme(title: "Late Talk", text: "Guests, music and conversation.", minutes: 60, genre: "Show")],
        [Programme(title: "Coastal Kitchen", text: "Fish soup from the northern islands.", minutes: 30, genre: "Cooking"),
         Programme(title: "City Lights", text: "A night in the city's oldest jazz club.", minutes: 45, genre: "Music"),
         Programme(title: "Harbour Stories", text: "The ferry crews who never sleep.", minutes: 45, genre: "Documentary"),
         Programme(title: "Quiz Night", text: "Four teams, one trophy.", minutes: 60, genre: "Show")],
        [Programme(title: "News at the Hour", text: "The latest headlines.", minutes: 15, genre: "News"),
         Programme(title: "Market Watch", text: "Business and markets.", minutes: 30, genre: "News"),
         Programme(title: "World Desk", text: "Reports from our correspondents.", minutes: 45, genre: "News"),
         Programme(title: "Weather Outlook", text: "The week ahead.", minutes: 15, genre: "News")],
        [Programme(title: "Match Day Live", text: "Both semi-finals, live.", minutes: 120, genre: "Sport"),
         Programme(title: "Cycling: Mountain Stage", text: "The queen stage over three passes.", minutes: 90, genre: "Sport"),
         Programme(title: "Sport Tonight", text: "Results and highlights.", minutes: 30, genre: "Sport")],
        [Programme(title: "The Long Winter", text: "Feature film. A village cut off by snow.", minutes: 110, genre: "Film"),
         Programme(title: "Night Train", text: "Feature film. Strangers on the last train south.", minutes: 95, genre: "Film")],
        [Programme(title: "Oceans Deep", text: "Life below two thousand metres.", minutes: 50, genre: "Documentary"),
         Programme(title: "Ancient Roads", text: "Following the old trade routes.", minutes: 50, genre: "Documentary"),
         Programme(title: "Wild North", text: "Wolves return to the forests.", minutes: 45, genre: "Documentary")],
        [Programme(title: "Robot Friends", text: "Animated series.", minutes: 25, genre: "Children"),
         Programme(title: "Island Adventures", text: "Animated series.", minutes: 25, genre: "Children"),
         Programme(title: "Draw with Me", text: "Painting for beginners.", minutes: 20, genre: "Children")],
        [Programme(title: "Gallery Hour", text: "Modern painting explained.", minutes: 60, genre: "Culture"),
         Programme(title: "Concert Evening", text: "Symphony No. 2, live from the concert hall.", minutes: 100, genre: "Music")],
        [Programme(title: "Metro Morning", text: "Local news and traffic.", minutes: 60, genre: "News"),
         Programme(title: "Street Food", text: "Markets of the old town.", minutes: 30, genre: "Cooking")],
        [Programme(title: "Summit Trails", text: "Hiking the ridge in one day.", minutes: 45, genre: "Travel"),
         Programme(title: "Alpine Railways", text: "The steepest lines of the Alps.", minutes: 45, genre: "Travel")],
        [Programme(title: "Studio Visit", text: "A sculptor at work.", minutes: 30, genre: "Culture"),
         Programme(title: "Short Films", text: "New work from young directors.", minutes: 60, genre: "Film")],
    ]

    private static func events(_ channel: Int, around now: Date) -> [GuideEventItem] {
        guard channel < schedules.count else { return [] }
        let programmes = schedules[channel]
        let calendar = Calendar.current
        let time = Date.FormatStyle(date: .omitted, time: .shortened)
        // Start in the morning so the list has a past, a present and a future.
        var start = calendar.date(bySettingHour: 6, minute: 0, second: 0, of: now)!
        start.addTimeInterval(Double(channel * 5 * 60))
        let end = calendar.date(byAdding: .day, value: 1, to: start)!
        var list: [GuideEventItem] = []
        var i = channel
        while start < end {
            let p = programmes[i % programmes.count]
            let stop = start.addingTimeInterval(Double(p.minutes * 60))
            let running = start <= now && now < stop
            let day = calendar.isDateInToday(start) ? String(localized: "Today") : String(localized: "Tomorrow")
            list.append(GuideEventItem(
                channelIndex: channel, channelName: names[channel].name, title: p.title, shortText: p.text,
                longText: p.text, day: day, timeText: "\(start.formatted(time)) – \(stop.formatted(time))",
                minutes: p.minutes, genre: p.genre, age: 0, running: running,
                progress: running ? now.timeIntervalSince(start) / stop.timeIntervalSince(start) : 0,
                startMs: start.timeIntervalSince1970 * 1000, endMs: stop.timeIntervalSince1970 * 1000))
            start = stop
            i += 1
        }
        return list
    }

    struct Content {
        var servers: [ServerItem] = []
        var channels: [ChannelItem] = []
        var events: [Int: [GuideEventItem]] = [:]
        var recordings: [RecordingEntry] = []
        var scan = ScanStateItem()
        var status = StatusItem()
    }

    static func content(now: Date = .now) -> Content {
        var c = Content()
        c.servers = [ServerItem(id: 0, name: "Living Room", host: "192.0.2.10", tuners: "DVB-C ×4", manual: false)]
        for (i, n) in names.enumerated() {
            let list = events(i, around: now)
            c.events[i] = list
            let current = list.firstIndex(where: \.running)
            let initials = n.name.split(separator: " ").prefix(2).compactMap(\.first).map(String.init).joined()
            c.channels.append(ChannelItem(
                id: i, row: i, number: i + 1, name: n.name, initials: initials, radio: n.radio, hd: n.hd,
                scrambled: false, favourite: [0, 3, 5].contains(i), favouriteLists: [0, 3, 5].contains(i) ? [0] : [],
                hidden: false, renamed: false, originalName: n.name, playable: true, hasGuide: !list.isEmpty,
                nowTitle: current.map { list[$0].title } ?? "", nowProgress: current.map { list[$0].progress } ?? 0,
                nextTitle: current.flatMap { $0 + 1 < list.count ? list[$0 + 1].title : nil } ?? "", logo: nil))
        }

        let hour = 3600.0
        func recording(_ id: String, _ channel: Int, _ title: String, _ start: Double, _ hours: Double,
                       _ state: RecordingEntry.State, _ bytes: Double) -> RecordingEntry {
            let from = now.addingTimeInterval(start * hour)
            return RecordingEntry(id: id, channelName: names[channel].name, title: title, description: "",
                                  start: from, end: from.addingTimeInterval(hours * hour), state: state,
                                  file: state == .scheduled ? "" : "\(id).ts", files: [], error: "", bytes: bytes,
                                  waiting: false)
        }
        c.recordings = [
            recording("r1", 3, "Match Day Live", -0.5, 2, .recording, 1.4e9),
            recording("r2", 4, "Night Train", 3, 1.6, .scheduled, 0),
            recording("r3", 0, "The Lighthouse Keeper", 26, 1.5, .scheduled, 0),
            recording("r4", 5, "Oceans Deep", -22, 0.85, .done, 2.1e9),
            recording("r5", 1, "Harbour Stories", -47, 0.75, .done, 1.8e9),
            recording("r6", 9, "Alpine Railways", -70, 0.75, .done, 1.9e9),
        ]

        c.scan = ScanStateItem(
            systems: ["dvbc"], running: false, detecting: false, hasResult: true, progress: 1,
            status: String(localized: "Search finished"), tvCount: 11, radioCount: 3, transponderCount: 6,
            found: names.map(\.name), locked: true)

        let playing = c.channels[0]
        let showing = c.events[0]?.first(where: \.running)
        c.status = StatusItem(
            currentServer: 0, currentChannel: playing.id, channelName: playing.name,
            channelNumber: playing.number, loadingChannels: false, message: "", streaming: true,
            videoRunning: true, paused: false, hasSignal: true, locked: true, signalLevel: 86,
            signalQuality: 94, nowTitle: showing?.title ?? "", nowTime: showing?.timeText ?? "",
            nowProgress: showing?.progress ?? 0, nextTitle: playing.nextTitle, nextTime: "", recordingCurrent: false)
        return c
    }
}

/// A drawn evening landscape, in place of a broadcast's picture.
struct DemoPicture: View {
    var body: some View {
        Canvas { context, size in
            let w = size.width, h = size.height
            context.fill(Path(CGRect(origin: .zero, size: size)), with: .linearGradient(
                Gradient(colors: [Color(red: 0.11, green: 0.16, blue: 0.38), Color(red: 0.55, green: 0.33, blue: 0.52),
                                  Color(red: 0.98, green: 0.62, blue: 0.38)]),
                startPoint: .zero, endPoint: CGPoint(x: 0, y: h * 0.7)))
            let sun = CGRect(x: w * 0.62, y: h * 0.38, width: h * 0.2, height: h * 0.2)
            context.fill(Path(ellipseIn: sun), with: .color(Color(red: 1, green: 0.86, blue: 0.6)))
            let ridges: [(base: Double, height: Double, colour: Color, seed: Double)] = [
                (0.62, 0.22, Color(red: 0.36, green: 0.27, blue: 0.45), 1),
                (0.72, 0.2, Color(red: 0.22, green: 0.18, blue: 0.34), 2.3),
                (0.84, 0.16, Color(red: 0.1, green: 0.09, blue: 0.18), 3.7),
            ]
            for r in ridges {
                var path = Path()
                path.move(to: CGPoint(x: 0, y: h))
                for step in 0...80 {
                    let x = Double(step) / 80
                    let y = sin(x * 7 + r.seed) * 0.5 + sin(x * 17 + r.seed * 2) * 0.25 + sin(x * 31 + r.seed) * 0.1
                    path.addLine(to: CGPoint(x: x * w, y: h * (r.base - r.height * (0.5 + y * 0.5))))
                }
                path.addLine(to: CGPoint(x: w, y: h))
                path.closeSubpath()
                context.fill(path, with: .color(r.colour))
            }
        }
        .aspectRatio(16 / 9, contentMode: .fit)
        .overlay(alignment: .bottom) {
            GeometryReader { g in
                Text("Up here, the evening comes early.")
                    .font(.system(size: g.size.height * 0.05, weight: .medium))
                    .foregroundStyle(.white)
                    .padding(.horizontal, 8)
                    .padding(.vertical, 2)
                    .background(.black.opacity(0.75))
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
                    .padding(.bottom, g.size.height * 0.08)
            }
        }
    }
}
