// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import MediaPlayer
import UIKit

/// What plays, for the lock screen and Control Center, and their buttons.
@MainActor
final class NowPlaying {
    private unowned let core: TvCore
    private var shown = false
    // Where the lock screen thinks the timeline is: it counts on by itself.
    private var reportedPosition = 0.0
    private var reportedAt = Date.distantPast

    init(core: TvCore) {
        self.core = core
        let commands = MPRemoteCommandCenter.shared()
        commands.playCommand.addTarget { [unowned self] _ in
            MainActor.assumeIsolated { self.core.setPaused(false) }
            return .success
        }
        commands.pauseCommand.addTarget { [unowned self] _ in
            MainActor.assumeIsolated { self.core.setPaused(true) }
            return .success
        }
        commands.togglePlayPauseCommand.addTarget { [unowned self] _ in
            MainActor.assumeIsolated { self.core.setPaused(!self.core.playbackPaused) }
            return .success
        }
        commands.skipBackwardCommand.preferredIntervals = [10]
        commands.skipBackwardCommand.addTarget { [unowned self] _ in
            MainActor.assumeIsolated { self.core.skip(-10) }
            return .success
        }
        commands.skipForwardCommand.preferredIntervals = [30]
        commands.skipForwardCommand.addTarget { [unowned self] _ in
            MainActor.assumeIsolated { self.core.skip(30) }
            return .success
        }
        commands.changePlaybackPositionCommand.addTarget { [unowned self] event in
            guard let event = event as? MPChangePlaybackPositionCommandEvent else { return .commandFailed }
            MainActor.assumeIsolated { self.core.seek(to: event.positionTime) }
            return .success
        }
        commands.nextTrackCommand.isEnabled = false
        commands.previousTrackCommand.isEnabled = false
        enableTimeline(false)
    }

    private var hasTimeline: Bool {
        (core.playerMode == .timeshift || core.playerMode == .file) && core.duration > 0
    }

    private func enableTimeline(_ on: Bool) {
        let commands = MPRemoteCommandCenter.shared()
        commands.skipBackwardCommand.isEnabled = on
        commands.skipForwardCommand.isEnabled = on
        commands.changePlaybackPositionCommand.isEnabled = on
    }

    /// After a change of channel, programme, pause or position.
    func update() {
        let title: String
        let detail: String
        var logo: URL?
        if let r = core.presentedRecording {
            title = r.title
            detail = r.channelName
        } else if core.status.streaming || core.status.videoRunning {
            // Not core.presented: Picture in Picture closes the player.
            let c = core.channel(core.status.currentChannel)
            title = core.status.channelName.isEmpty ? c?.name ?? "" : core.status.channelName
            detail = core.status.nowTitle
            logo = c?.logo
        } else {
            clear()
            return
        }

        var info: [String: Any] = [
            MPMediaItemPropertyTitle: title,
            MPMediaItemPropertyArtist: detail,
            MPNowPlayingInfoPropertyMediaType: MPNowPlayingInfoMediaType.video.rawValue,
            MPNowPlayingInfoPropertyPlaybackRate: core.playbackPaused ? 0.0 : 1.0,
        ]
        let timeline = hasTimeline
        if timeline {
            info[MPMediaItemPropertyPlaybackDuration] = core.duration
            info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = core.position
        } else {
            info[MPNowPlayingInfoPropertyIsLiveStream] = true
        }
        if let logo, let image = UIImage(contentsOfFile: logo.path) {
            info[MPMediaItemPropertyArtwork] = MPMediaItemArtwork(boundsSize: image.size) { _ in image }
        }
        MPNowPlayingInfoCenter.default().nowPlayingInfo = info
        enableTimeline(timeline)
        reportedPosition = core.position
        reportedAt = .now
        shown = true
    }

    /// The player reports its position several times a second; the lock
    /// screen only needs to hear of jumps.
    func positionChanged() {
        guard shown, hasTimeline else { return }
        let expected = reportedPosition + (core.playbackPaused ? 0 : Date.now.timeIntervalSince(reportedAt))
        if abs(core.position - expected) > 2 { update() }
    }

    func clear() {
        guard shown else { return }
        MPNowPlayingInfoCenter.default().nowPlayingInfo = nil
        enableTimeline(false)
        shown = false
    }
}
