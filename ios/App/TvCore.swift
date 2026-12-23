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
    let number: Int
    let name: String
    let initials: String
    let radio: Bool
    let hd: Bool
    let scrambled: Bool
    let favourite: Bool
    let playable: Bool
    let nowTitle: String
    let nowProgress: Double
    let nextTitle: String
    let logo: URL?
}

struct StatusItem {
    var currentServer = -1
    var currentChannel = -1
    var channelName = ""
    var channelNumber = 0
    var loadingChannels = false
    var message = ""
    var streaming = false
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
}

/// The C++ core for SwiftUI. Everything runs on the main thread.
@MainActor
final class TvCore: ObservableObject {
    static let shared = TvCore()

    @Published private(set) var servers: [ServerItem] = []
    @Published private(set) var channels: [ChannelItem] = []
    @Published private(set) var status = StatusItem()
    @Published private(set) var audioTracks: [TsAudioTrack] = []
    @Published private(set) var selectedAudio = -1
    @Published private(set) var subtitleTracks: [TsSubtitleTrack] = []
    @Published private(set) var selectedSubtitles = -1
    /// The channel the player shows; nil while it is closed.
    @Published var presented: ChannelItem?
    @Published var pipActive = false
    @Published var pipPossible = false

    /// The picture; it lives as long as the app.
    let videoView = VideoLayerView()
    private lazy var player = TsPlayer(layer: videoView.displayLayer)
    private(set) lazy var pictureInPicture = PictureInPicture(layer: videoView.displayLayer, core: self)

    private var started = false

    private init() {}

    func start() {
        guard !started else { return }
        started = true
        let context = Unmanaged.passUnretained(self).toOpaque()
        qsatip.start({ context, changes in
            let core = Unmanaged<TvCore>.fromOpaque(context!).takeUnretainedValue()
            MainActor.assumeIsolated { core.refresh(Int(changes)) }
        }, context)
        _ = pictureInPicture
        player.preferredAudioLanguage = UserDefaults.standard.string(forKey: "audioLanguage")
        player.tracksChanged = { [weak self] tracks, selected in
            self?.audioTracks = tracks
            self?.selectedAudio = selected
        }
        player.preferredSubtitleLanguage = UserDefaults.standard.string(forKey: "subtitleLanguage")
        player.subtitleTracksChanged = { [weak self] tracks, selected in
            self?.subtitleTracks = tracks
            self?.selectedSubtitles = selected
        }
        videoView.subtitleLayer = player.subtitleLayer
        player.videoSizeChanged = { [weak self] size in
            self?.videoView.videoSize = size
        }
        qsatip.setStreamHandler({ context in
            let core = Unmanaged<TvCore>.fromOpaque(context!).takeUnretainedValue()
            MainActor.assumeIsolated { core.player.restart() }
        }, context)
    }

    var currentServer: ServerItem? {
        servers.first { $0.id == status.currentServer }
    }

    func selectServer(_ server: ServerItem) { qsatip.selectServer(Int32(server.id)) }
    func addServer(_ address: String) { qsatip.addServer(std.string(address)) }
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

    func setFilter(_ text: String) { qsatip.setChannelFilter(std.string(text)) }
    func play(_ channel: ChannelItem) {
        try? AVAudioSession.sharedInstance().setActive(true)
        qsatip.play(Int32(channel.id))
    }
    func stop() {
        player.stop()
        qsatip.stop()
    }

    /// The choice is kept for the next channels too.
    func selectAudio(_ track: TsAudioTrack) {
        player.selectAudioTrack(track.streamIndex)
        if !track.language.isEmpty {
            UserDefaults.standard.set(track.language, forKey: "audioLanguage")
            player.preferredAudioLanguage = track.language
        }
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
        pictureInPicture.playbackChanged()
    }

    private func refresh(_ changes: Int) {
        if changes & Int(qsatip.ServersChanged.rawValue) != 0 {
            var list: [ServerItem] = []
            for (row, s) in qsatip.servers().enumerated() {
                list.append(ServerItem(id: row, name: String(s.name), host: String(s.host),
                                       tuners: String(s.tuners), manual: s.manual))
            }
            servers = list
        }
        if changes & Int(qsatip.ChannelsChanged.rawValue) != 0 {
            var list: [ChannelItem] = []
            for c in qsatip.channels() {
                let logo = String(c.logo)
                list.append(ChannelItem(
                    id: Int(c.index), number: Int(c.number), name: String(c.name),
                    initials: String(c.initials), radio: c.radio, hd: c.hd, scrambled: c.scrambled,
                    favourite: c.favourite, playable: c.playable, nowTitle: String(c.nowTitle),
                    nowProgress: c.nowProgress, nextTitle: String(c.nextTitle),
                    logo: logo.isEmpty ? nil : URL(string: logo)))
            }
            channels = list
        }
        if changes & Int(qsatip.StatusChanged.rawValue) != 0 {
            let s = qsatip.status()
            status = StatusItem(
                currentServer: Int(s.currentServer), currentChannel: Int(s.currentChannel),
                channelName: String(s.channelName), channelNumber: Int(s.channelNumber),
                loadingChannels: s.loadingChannels, message: String(s.message),
                streaming: s.streaming, videoRunning: s.videoRunning, paused: s.paused,
                hasSignal: s.hasSignal, locked: s.locked, signalLevel: Int(s.signalLevel),
                signalQuality: Int(s.signalQuality), nowTitle: String(s.nowTitle),
                nowTime: String(s.nowTime), nowProgress: s.nowProgress,
                nextTitle: String(s.nextTitle), nextTime: String(s.nextTime))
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

    override func layoutSubviews() {
        super.layoutSubviews()
        // Subtitles cover the picture, not the bars around it.
        subtitleLayer?.frame = videoSize.width > 0 && videoSize.height > 0
            ? AVMakeRect(aspectRatio: videoSize, insideRect: bounds) : bounds
    }
}

/// Shows the one video view wherever the player is.
struct VideoView: UIViewRepresentable {
    func makeUIView(context: Context) -> VideoLayerView { TvCore.shared.videoView }
    func updateUIView(_ view: VideoLayerView, context: Context) {}
}
