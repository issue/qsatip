// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import AVFoundation
import QSatipCore
import SwiftUI

struct ServerItem: Identifiable, Hashable {
    let id: Int
    let name: String
    let host: String
    let tuners: String
    let manual: Bool
}

struct ChannelItem: Identifiable, Hashable {
    let id: Int
    /// Position in the current view, for moving.
    let row: Int
    let number: Int
    let name: String
    let initials: String
    let radio: Bool
    let hd: Bool
    let scrambled: Bool
    let favourite: Bool
    /// The favourites lists that hold it, from 0.
    let favouriteLists: [Int]
    let hidden: Bool
    let renamed: Bool
    let originalName: String
    let playable: Bool
    let hasGuide: Bool
    let nowTitle: String
    let nowProgress: Double
    let nextTitle: String
    let logo: URL?
}

struct GuideEventItem: Identifiable, Hashable {
    var id: String { "\(channelIndex)-\(Int64(startMs))" }
    let channelIndex: Int
    let channelName: String
    let title: String
    let shortText: String
    let longText: String
    let day: String
    let timeText: String
    let minutes: Int
    let genre: String
    let age: Int
    let running: Bool
    let progress: Double
    let startMs: Double
    let endMs: Double
}

struct GuideUpdateItem {
    var running = false
    var progress = 0.0
    var status = ""
}

struct ScanStateItem {
    var systems: [String] = []
    var running = false
    var detecting = false
    var hasResult = false
    var progress = 0.0
    var status = ""
    var tvCount = 0
    var radioCount = 0
    var transponderCount = 0
    var found: [String] = []
    var locked = false
    /// In percent. Both 0 without a report from the server.
    var signalLevel = 0
    var signalQuality = 0
}

/// Pointing a dish: how well one transponder comes in.
struct FinderItem {
    var running = false
    var checking = false
    var checkProgress = 0.0
    /// "waiting", "nothing", "signal", "found", "past", "checking", "checked" or "other"
    var phase = ""
    var title = ""
    var text = ""
    var satellite = ""
    var transponder = ""
    var input = 1
    /// In percent. Level and quality are both 0 without a report from the server.
    var level = 0
    var quality = 0
    var best = 0

    var reported: Bool { level > 0 || quality > 0 }
}

struct ScanChoiceItem: Identifiable, Hashable {
    var id: String { value }
    let value: String
    let name: String
}

struct SatellitePositionItem: Identifiable, Hashable {
    var id: Int { orbital }
    let orbital: Int
    let name: String
    let satellites: String
}

struct LogoStateItem {
    var enabled = false
    var ready = false
    var count = 0
    var status = ""
    var country = ""
    var automaticCountry = ""
    var automaticCountryName = ""
}

struct LogoCountryItem: Identifiable, Hashable {
    let code: String
    let name: String
    var id: String { code }
}

struct LogoChoiceItem: Identifiable {
    let path: String
    let url: String
    let country: String

    var id: String { path }
    /// "zdf-de.png" without its extension.
    var name: String { String((path.split(separator: "/").last ?? "").dropLast(4)) }
}

struct RecordingEntry: Identifiable, Hashable {
    enum State: String { case scheduled, recording, done, failed, missed }
    let id: String
    let channelName: String
    let title: String
    let description: String
    let start: Date
    let end: Date
    let state: State
    let file: String
    /// With its further parts, those that are there.
    let files: [String]
    let error: String
    let bytes: Double
    let waiting: Bool

    var playable: Bool { !file.isEmpty && (state == .recording || state == .done || bytes > 0) }
}

struct StatusItem {
    var currentServer = -1
    var currentChannel = -1
    var channelName = ""
    var channelNumber = 0
    var loadingChannels = false
    var message = ""
    var streaming = false
    /// Playing, but no data comes: the picture stands still.
    var dataMissing = false
    var videoRunning = false
    var paused = false
    var hasSignal = false
    var locked = false
    var signalLevel = 0
    var signalQuality = 0
    var nowTitle = ""
    var nowTime = ""
    var nowProgress = 0.0
    var nextTitle = ""
    var nextTime = ""
    var recordingCurrent = false
}

/// The C++ core for SwiftUI. Everything runs on the main thread.
@MainActor
final class TvCore: ObservableObject {
    static let shared = TvCore()

    @Published private(set) var servers: [ServerItem] = []
    /// The addresses added by hand, as they were given.
    @Published private(set) var manualServers: [String] = []
    @Published private(set) var channels: [ChannelItem] = []
    /// "All channels", "TV", "Radio", then the favourites lists.
    @Published private(set) var channelViews: [String] = []
    @Published private(set) var channelView = 0
    @Published private(set) var canReorder = false
    @Published private(set) var status = StatusItem()
    @Published private(set) var guideUpdate = GuideUpdateItem()
    /// The guide update goes on when the user leaves the app.
    @Published private(set) var guideInBackground = false
    @Published private(set) var scan = ScanStateItem()
    /// The channel search goes on when the user leaves the app.
    @Published private(set) var scanInBackground = false
    @Published private(set) var finder = FinderItem()
    /// Per input from 1: the orbital position it receives, nil when unused.
    @Published private(set) var antenna: [Int?] = []
    /// Goes up whenever the guide has new data, for views to fetch again.
    @Published private(set) var guideVersion = 0
    @Published private(set) var audioTracks: [TsAudioTrack] = []
    @Published private(set) var selectedAudio = -1
    @Published private(set) var subtitleTracks: [TsSubtitleTrack] = []
    @Published private(set) var selectedSubtitles = -1
    /// The channel the player shows; nil while it is closed.
    @Published var presented: ChannelItem?
    /// The recording the player shows instead.
    @Published var presentedRecording: RecordingEntry?
    @Published private(set) var recordings: [RecordingEntry] = []
    @Published private(set) var logos = LogoStateItem()

    /// Where the player is: for timeshift and recordings, a timeline in seconds.
    @Published private(set) var playerMode = TsPlayerMode.none
    @Published private(set) var position = 0.0
    @Published private(set) var duration = 0.0
    @Published private(set) var atLiveEdge = true
    @Published private(set) var ended = false
    /// Minutes of live TV kept to go back in; 0 is off. From the next channel on.
    @Published var timeshiftMinutes = UserDefaults.standard.object(forKey: "timeshiftMinutes") as? Int ?? 30 {
        didSet {
            UserDefaults.standard.set(timeshiftMinutes, forKey: "timeshiftMinutes")
            player.timeshiftMinutes = timeshiftMinutes
        }
    }
    /// The picture fills the screen in landscape, cut at the edges.
    @Published var fillScreen = UserDefaults.standard.bool(forKey: "fillScreen") {
        didSet {
            UserDefaults.standard.set(fillScreen, forKey: "fillScreen")
            videoView.fill = fillScreen
        }
    }
    @Published var pipActive = false
    /// Paused by the user, from the player or the lock screen.
    private(set) var playbackPaused = false
    @Published var pipPossible = false

    /// The picture; it lives as long as the app.
    let videoView = VideoLayerView()
    private lazy var player = TsPlayer(layer: videoView.displayLayer)
    private(set) lazy var pictureInPicture = PictureInPicture(layer: videoView.displayLayer, core: self)
    private lazy var nowPlaying = NowPlaying(core: self)
    private lazy var guideWork: BackgroundWork = BackgroundWork(name: "guide") {
        let u = qsatip.guideUpdate()
        return (u.progress, String(u.status))
    } changed: { [weak self] in
        guard let self else { return }
        guideInBackground = guideWork.granted
    } stop: {
        qsatip.cancelGuideUpdate()
    }
    private lazy var scanWork: BackgroundWork = BackgroundWork(name: "search") {
        let s = qsatip.scanState()
        return (s.progress, String(s.status))
    } changed: { [weak self] in
        guard let self else { return }
        scanInBackground = scanWork.granted
    } stop: {
        qsatip.cancelScan()
    }

    private var started = false
    private var demoEvents: [Int: [GuideEventItem]] = [:]

    private init() {}

    func start() {
        guard !started else { return }
        started = true
        if Demo.on { return showDemo() }
        let context = Unmanaged.passUnretained(self).toOpaque()
        qsatip.start({ context, changes in
            let core = Unmanaged<TvCore>.fromOpaque(context!).takeUnretainedValue()
            MainActor.assumeIsolated { core.refresh(Int(changes)) }
        }, context)
        _ = pictureInPicture
        _ = nowPlaying
        player.languages = Self.soundLanguages()
        player.tracksChanged = { [weak self] tracks, selected in
            self?.audioTracks = tracks
            self?.selectedAudio = selected
        }
        player.preferredSubtitleLanguage = UserDefaults.standard.string(forKey: "subtitleLanguage")
            .flatMap(Self.alpha3)
        player.subtitleTracksChanged = { [weak self] tracks, selected in
            self?.subtitleTracks = tracks
            self?.selectedSubtitles = selected
        }
        videoView.subtitleLayer = player.subtitleLayer
        videoView.fill = fillScreen
        player.timeshiftMinutes = timeshiftMinutes
        player.progressChanged = { [weak self] in
            guard let self else { return }
            playerMode = player.mode
            position = player.position
            duration = player.duration
            atLiveEdge = player.live
            ended = player.ended
            nowPlaying.positionChanged()
        }
        player.videoSizeChanged = { [weak self] size in
            self?.videoView.videoSize = size
        }
        qsatip.setStreamHandler({ context in
            let core = Unmanaged<TvCore>.fromOpaque(context!).takeUnretainedValue()
            MainActor.assumeIsolated { core.player.restart() }
        }, context)
        // In the background only the sound plays, unless Picture in Picture
        // shows the picture.
        let center = NotificationCenter.default
        center.addObserver(forName: UIApplication.didEnterBackgroundNotification, object: nil,
                           queue: .main) { [weak self] _ in
            MainActor.assumeIsolated {
                guard let self, !self.pipActive else { return }
                self.player.videoShown = false
            }
        }
        center.addObserver(forName: UIApplication.willEnterForegroundNotification, object: nil,
                           queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.player.videoShown = true }
        }
    }

    var currentServer: ServerItem? {
        servers.first { $0.id == status.currentServer }
    }

    func selectServer(_ server: ServerItem) { qsatip.selectServer(Int32(server.id)) }
    func addServer(_ address: String) { qsatip.addServer(std.string(address)) }
    /// The server goes from the list, unless discovery still finds it.
    func removeManualServer(_ address: String) { qsatip.removeManualServer(std.string(address)) }
    /// Whether to ask for the channel order before importServerList().
    var askForOrder: Bool { qsatip.askForOrder() }
    /// 0 not chosen yet, 1 the user's, 2 the server's.
    var channelOrder: Int {
        get { Int(qsatip.channelOrder()) }
        set {
            objectWillChange.send()
            qsatip.setChannelOrder(Int32(newValue))
        }
    }
    /// Merges the server's own channel list into the saved one.
    func importServerList() async {
        qsatip.importServerList()
        try? await Task.sleep(for: .milliseconds(300))
        for _ in 0..<100 where status.loadingChannels {
            try? await Task.sleep(for: .milliseconds(100))
        }
    }

    /// 0 RTP over UDP, 1 RTP over TCP, 2 HTTP; from the next channel on.
    var transport: Int {
        get { Int(qsatip.transport()) }
        set {
            objectWillChange.send()
            qsatip.setTransport(Int32(newValue))
        }
    }

    func guideEvents(_ channel: ChannelItem) -> [GuideEventItem] {
        if Demo.on { return demoEvents[channel.id] ?? [] }
        return qsatip.guideEvents(Int32(channel.id)).map(Self.event)
    }
    func searchGuide(_ text: String) -> [GuideEventItem] {
        if Demo.on { return demoEvents.values.joined().filter { $0.title.localizedCaseInsensitiveContains(text) } }
        return qsatip.searchGuide(std.string(text)).map(Self.event)
    }
    func updateGuide() {
        stop()
        qsatip.updateGuide()
        if qsatip.guideUpdate().running { guideWork.begin(title: "Updating the guide") }
    }
    func cancelGuideUpdate() { qsatip.cancelGuideUpdate() }
    func channel(_ index: Int) -> ChannelItem? { channels.first { $0.id == index } }

    /// iOS pauses the app when the screen locks, and these take minutes.
    private func updateIdleTimer() {
        let busy = guideUpdate.running || scan.running || scan.detecting || finder.running
        if UIApplication.shared.isIdleTimerDisabled != busy { UIApplication.shared.isIdleTimerDisabled = busy }
    }

    private static func event(_ e: qsatip.GuideEvent) -> GuideEventItem {
        GuideEventItem(
            channelIndex: Int(e.channelIndex), channelName: String(e.channelName),
            title: String(e.title), shortText: String(e.shortText), longText: String(e.longText),
            day: String(e.day), timeText: String(e.timeText), minutes: Int(e.minutes),
            genre: String(e.genre), age: Int(e.age), running: e.running, progress: e.progress,
            startMs: e.startMs, endMs: e.endMs)
    }

    func scanCountries(_ system: String) -> [ScanChoiceItem] {
        qsatip.scanCountries(std.string(system)).map { ScanChoiceItem(value: String($0.value), name: String($0.name)) }
    }
    func scanRegions(_ system: String, country: String) -> [ScanChoiceItem] {
        qsatip.scanRegions(std.string(system), std.string(country))
            .map { ScanChoiceItem(value: String($0.value), name: String($0.name)) }
    }
    func scanDefaultCountry(_ system: String) -> String { String(qsatip.scanDefaultCountry(std.string(system))) }
    /// Stops playback first: the search needs the tuner.
    @discardableResult
    func startScan(_ options: qsatip.ScanOptions) -> Bool {
        player.stop()
        guard qsatip.startScan(options) else { return false }
        scanWork.begin(title: "Searching for channels")
        return true
    }
    func cancelScan() { qsatip.cancelScan() }
    func saveScan() { qsatip.saveScan() }
    func discardScan() { qsatip.discardScan() }

    lazy var satellitePositions: [SatellitePositionItem] = qsatip.satellitePositions().map {
        SatellitePositionItem(orbital: Int($0.orbital), name: String($0.name), satellites: String($0.satellites))
    }
    func positionName(_ orbital: Int) -> String { String(qsatip.positionName(Int32(orbital))) }
    /// src counts from 1; nil marks the input unused.
    func setAntenna(src: Int, orbital: Int?) {
        var input = qsatip.AntennaInput()
        input.used = orbital != nil
        input.orbital = Int32(orbital ?? 0)
        qsatip.setAntenna(Int32(src), input)
    }
    func setInputCount(_ count: Int) { qsatip.setInputCount(Int32(count)) }
    func detectSatellites() {
        player.stop()
        if qsatip.detectSatellites() { scanWork.begin(title: "Detecting satellites") }
    }

    /// The transponders of a satellite, the ones likely to be on air first.
    func finderTransponders(_ orbital: Int) -> [String] {
        qsatip.finderTransponders(Int32(orbital)).map { String($0) }
    }
    /// Stops playback first: it needs a tuner.
    func startFinder(input: Int, orbital: Int, transponder: Int) {
        stop()
        try? AVAudioSession.sharedInstance().setActive(true)
        _ = qsatip.startFinder(Int32(input), Int32(orbital), Int32(transponder))
    }
    func stopFinder() { qsatip.stopFinder() }
    func pauseFinder(_ paused: Bool) { qsatip.pauseFinder(paused) }
    func resetFinderBest() { qsatip.resetFinderBest() }
    /// Tries the known satellites, which takes up to a minute.
    func checkSatellite() { qsatip.checkSatellite() }

    static let firstFavouriteView = Int(qsatip.FirstFavouriteView)
    var favouriteLists: [String] { Array(channelViews.dropFirst(Self.firstFavouriteView)) }

    func setChannelView(_ view: Int) { qsatip.setChannelView(Int32(view)) }
    func setEditing(_ editing: Bool) { qsatip.setEditing(editing) }
    /// SwiftUI's destination counts before the move; the core wants the final row.
    func moveChannels(from source: IndexSet, to destination: Int) {
        guard let from = source.first else { return }
        qsatip.moveChannel(Int32(from), Int32(destination > from ? destination - 1 : destination))
    }
    func rename(_ channel: ChannelItem, to name: String) { qsatip.renameChannel(Int32(channel.id), std.string(name)) }
    func setHidden(_ channel: ChannelItem, _ hidden: Bool) { qsatip.setChannelHidden(Int32(channel.id), hidden) }
    func remove(_ channel: ChannelItem) { qsatip.removeChannel(Int32(channel.id)) }
    func sortByName() { qsatip.sortChannelsByName() }
    func sortByNumber() { qsatip.sortChannelsByNumber() }
    func setFavourite(_ channel: ChannelItem, list: Int, _ on: Bool) {
        qsatip.setFavourite(Int32(channel.id), Int32(list), on)
    }
    /// Shows the new list and returns its index among the favourites lists.
    @discardableResult
    func addFavouriteList(_ name: String) -> Int {
        let view = Int(qsatip.addFavouriteList(std.string(name)))
        return view - Self.firstFavouriteView
    }
    func renameFavouriteList(_ list: Int, to name: String) { qsatip.renameFavouriteList(Int32(list), std.string(name)) }
    func removeFavouriteList(_ list: Int) { qsatip.removeFavouriteList(Int32(list)) }

    func setLogosEnabled(_ on: Bool) { qsatip.setLogosEnabled(on) }
    func reloadLogos() { qsatip.reloadLogos() }
    func logoCountries() -> [LogoCountryItem] {
        qsatip.logoCountries().map { LogoCountryItem(code: String($0.code), name: String($0.name)) }
    }
    func setLogoCountry(_ code: String) { qsatip.setLogoCountry(std.string(code)) }
    func logoCandidates(_ channel: ChannelItem) -> [LogoChoiceItem] {
        qsatip.logoCandidates(Int32(channel.id)).map(Self.logoChoice)
    }
    func searchLogos(_ text: String) -> [LogoChoiceItem] {
        qsatip.searchLogos(std.string(text)).map(Self.logoChoice)
    }
    func channelLogo(_ channel: ChannelItem) -> String { String(qsatip.channelLogo(Int32(channel.id))) }
    func setChannelLogo(_ channel: ChannelItem, _ path: String) {
        qsatip.setChannelLogo(Int32(channel.id), std.string(path))
    }
    private static func logoChoice(_ c: qsatip.LogoChoice) -> LogoChoiceItem {
        LogoChoiceItem(path: String(c.path), url: String(c.url), country: String(c.country))
    }

    func toggleRecording() { qsatip.toggleRecording() }
    @discardableResult
    func record(_ event: GuideEventItem) -> Bool {
        var e = qsatip.GuideEvent()
        e.channelIndex = Int32(event.channelIndex)
        e.title = std.string(event.title)
        e.shortText = std.string(event.shortText)
        e.startMs = event.startMs
        e.endMs = event.endMs
        return qsatip.recordEvent(e)
    }
    func isPlanned(_ event: GuideEventItem) -> Bool {
        _ = recordings // read again when the list changes
        return qsatip.isPlanned(Int32(event.channelIndex), event.startMs)
    }
    func stopRecording(_ r: RecordingEntry) { qsatip.stopRecording(std.string(r.id)) }
    func removeRecording(_ r: RecordingEntry, deleteFile: Bool) { qsatip.removeRecording(std.string(r.id), deleteFile) }
    func renameRecording(_ r: RecordingEntry, to name: String) { _ = qsatip.renameRecording(std.string(r.id), std.string(name)) }
    func retryRecording(_ r: RecordingEntry) { qsatip.retryRecording(std.string(r.id)) }
    var padBefore: Int {
        get { Int(qsatip.recordingPadBefore()) }
        set { objectWillChange.send(); qsatip.setRecordingPadding(Int32(newValue), Int32(padAfter)) }
    }
    var padAfter: Int {
        get { Int(qsatip.recordingPadAfter()) }
        set { objectWillChange.send(); qsatip.setRecordingPadding(Int32(padBefore), Int32(newValue)) }
    }

    /// Live TV stops; the recording plays in the player.
    func play(_ recording: RecordingEntry) {
        guard recording.playable else { return }
        qsatip.stop()
        try? AVAudioSession.sharedInstance().setActive(true)
        presented = nil
        presentedRecording = recording
        playbackPaused = false
        player.playFile(recording.file, growing: recording.state == .recording)
        nowPlaying.update()
    }
    func seek(to position: Double) { player.seek(to: position) }
    func skip(_ seconds: Double) { player.skip(seconds) }
    func goLive() { player.goLive() }

    func setFilter(_ text: String) { qsatip.setChannelFilter(std.string(text)) }
    func play(_ channel: ChannelItem) {
        presentedRecording = nil
        playbackPaused = false
        try? AVAudioSession.sharedInstance().setActive(true)
        qsatip.play(Int32(channel.id))
    }
    func stop() {
        player.stop()
        qsatip.stop()
        playbackPaused = false
        nowPlaying.clear()
    }

    /// The choice is kept for the next channels too.
    func selectAudio(_ track: TsAudioTrack) {
        player.selectAudioTrack(track.streamIndex)
        if !track.language.isEmpty {
            UserDefaults.standard.set(track.language, forKey: "audioLanguage")
            player.languages = Self.soundLanguages()
        }
    }

    /// As the player wants languages: ISO 639-2, such as "deu" for "de".
    /// Earlier versions kept two letters.
    private static func alpha3(_ code: String) -> String? {
        if code.isEmpty { return nil }
        return Locale.Language(identifier: code).languageCode?.identifier(.alpha3) ?? code
    }

    /// The sound chosen last, then the phone's languages.
    private static func soundLanguages() -> [String] {
        var languages: [String] = []
        let chosen = UserDefaults.standard.string(forKey: "audioLanguage") ?? ""
        for code in [chosen] + Locale.preferredLanguages {
            if let code = alpha3(code), !languages.contains(code) { languages.append(code) }
        }
        return languages
    }

    /// nil turns them off. The choice is kept for the next channels too.
    func selectSubtitles(_ track: TsSubtitleTrack?) {
        player.selectSubtitleTrack(track?.trackId ?? -1)
        let language = track?.language ?? ""
        UserDefaults.standard.set(language, forKey: "subtitleLanguage")
        player.preferredSubtitleLanguage = language.isEmpty ? nil : language
    }

    func setPaused(_ paused: Bool) {
        player.paused = paused
        qsatip.setPaused(paused)
        playbackPaused = paused
        pictureInPicture.playbackChanged()
        nowPlaying.update()
    }

    /// Invented content for screenshots, with the core never started.
    private func showDemo() {
        let c = Demo.content()
        servers = c.servers
        channels = c.channels
        channelViews = ["All Channels", "TV", "Radio", "Favourites"]
        demoEvents = c.events
        recordings = c.recordings
        scan = c.scan
        status = c.status
        guideVersion += 1
        if Demo.screen == "player" {
            presented = c.channels[0]
            playerMode = .timeshift
            duration = 30 * 60
            position = 22 * 60
            atLiveEdge = false
        }
    }

    private func refresh(_ changes: Int) {
        if changes & Int(qsatip.ServersChanged.rawValue) != 0 {
            var list: [ServerItem] = []
            for (row, s) in qsatip.servers().enumerated() {
                list.append(ServerItem(id: row, name: String(s.name), host: String(s.host),
                                       tuners: String(s.tuners), manual: s.manual))
            }
            servers = list
            manualServers = qsatip.manualServers().map { String($0) }
        }
        if changes & Int(qsatip.ChannelsChanged.rawValue) != 0 {
            var list: [ChannelItem] = []
            for c in qsatip.channels() {
                let logo = String(c.logo)
                list.append(ChannelItem(
                    id: Int(c.index), row: Int(c.row), number: Int(c.number), name: String(c.name),
                    initials: String(c.initials), radio: c.radio, hd: c.hd, scrambled: c.scrambled,
                    favourite: c.favourite, favouriteLists: c.favouriteLists.map { Int($0) },
                    hidden: c.hidden, renamed: c.renamed, originalName: String(c.originalName),
                    playable: c.playable, hasGuide: c.hasGuide, nowTitle: String(c.nowTitle),
                    nowProgress: c.nowProgress, nextTitle: String(c.nextTitle),
                    logo: logo.isEmpty ? nil : URL(string: logo)))
            }
            channels = list
            channelViews = qsatip.channelViews().map { String($0) }
            channelView = Int(qsatip.channelView())
            canReorder = qsatip.canReorder()
        }
        if changes & Int(qsatip.GuideChanged.rawValue) != 0 {
            let u = qsatip.guideUpdate()
            guideUpdate = GuideUpdateItem(running: u.running, progress: u.progress, status: String(u.status))
            guideVersion += 1
            if !u.running { guideWork.end() }
            updateIdleTimer()
        }
        if changes & Int(qsatip.ScanChanged.rawValue) != 0 {
            let s = qsatip.scanState()
            scan = ScanStateItem(
                systems: s.systems.map { String($0) }, running: s.running, detecting: s.detecting,
                hasResult: s.hasResult, progress: s.progress, status: String(s.status),
                tvCount: Int(s.tvCount), radioCount: Int(s.radioCount),
                transponderCount: Int(s.transponderCount), found: s.found.map { String($0) },
                locked: s.locked, signalLevel: Int(s.signalLevel), signalQuality: Int(s.signalQuality))
            antenna = qsatip.antenna().map { $0.used ? Int($0.orbital) : nil }
            if !s.running { scanWork.end() }
            updateIdleTimer()
        }
        if changes & Int(qsatip.FinderChanged.rawValue) != 0 {
            let f = qsatip.finderState()
            finder = FinderItem(
                running: f.running, checking: f.checking, checkProgress: f.checkProgress, phase: String(f.phase),
                title: String(f.title), text: String(f.text), satellite: String(f.satellite),
                transponder: String(f.transponder), input: Int(f.input), level: Int(f.level),
                quality: Int(f.quality), best: Int(f.best))
            updateIdleTimer()
        }
        if changes & Int(qsatip.LogosChanged.rawValue) != 0 {
            let l = qsatip.logoState()
            logos = LogoStateItem(enabled: l.enabled, ready: l.ready, count: Int(l.count), status: String(l.status),
                                  country: String(l.country), automaticCountry: String(l.automaticCountry),
                                  automaticCountryName: String(l.automaticCountryName))
        }
        if changes & Int(qsatip.RecordingsChanged.rawValue) != 0 {
            recordings = qsatip.recordings().map { r in
                RecordingEntry(
                    id: String(r.id), channelName: String(r.channelName), title: String(r.title),
                    description: String(r.description),
                    start: Date(timeIntervalSince1970: r.startMs / 1000),
                    end: Date(timeIntervalSince1970: r.endMs / 1000),
                    state: RecordingEntry.State(rawValue: String(r.state)) ?? .failed,
                    file: String(r.file), files: r.files.map { String($0) }, error: String(r.error), bytes: r.bytes, waiting: r.waiting)
            }
        }
        if changes & Int(qsatip.StatusChanged.rawValue) != 0 {
            let s = qsatip.status()
            status = StatusItem(
                currentServer: Int(s.currentServer), currentChannel: Int(s.currentChannel),
                channelName: String(s.channelName), channelNumber: Int(s.channelNumber),
                loadingChannels: s.loadingChannels, message: String(s.message),
                streaming: s.streaming, dataMissing: s.dataMissing, videoRunning: s.videoRunning, paused: s.paused,
                hasSignal: s.hasSignal, locked: s.locked, signalLevel: Int(s.signalLevel),
                signalQuality: Int(s.signalQuality), nowTitle: String(s.nowTitle),
                nowTime: String(s.nowTime), nowProgress: s.nowProgress,
                nextTitle: String(s.nextTitle), nextTime: String(s.nextTime),
                recordingCurrent: s.recordingCurrent)
            nowPlaying.update()
        }
    }
}

/// A view backed by the layer the player shows the picture in.
final class VideoLayerView: UIView {
    override class var layerClass: AnyClass { AVSampleBufferDisplayLayer.self }
    var displayLayer: AVSampleBufferDisplayLayer { layer as! AVSampleBufferDisplayLayer }

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .black
        displayLayer.videoGravity = .resizeAspect
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    var subtitleLayer: CALayer? {
        didSet {
            oldValue?.removeFromSuperlayer()
            if let subtitleLayer { layer.addSublayer(subtitleLayer) }
            setNeedsLayout()
        }
    }

    var videoSize = CGSize.zero {
        didSet { setNeedsLayout() }
    }

    var fill = false {
        didSet { setNeedsLayout() }
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        displayLayer.videoGravity = fill && bounds.width > bounds.height ? .resizeAspectFill : .resizeAspect
        // Subtitles cover the whole picture, not the bars around it. They stay
        // there when it fills the screen, so none are cut off.
        subtitleLayer?.frame = videoSize.width > 0 && videoSize.height > 0
            ? AVMakeRect(aspectRatio: videoSize, insideRect: bounds) : bounds
    }
}

/// Shows the one video view wherever the player is.
struct VideoView: UIViewRepresentable {
    func makeUIView(context: Context) -> VideoLayerView { TvCore.shared.videoView }
    func updateUIView(_ view: VideoLayerView, context: Context) {}
}
