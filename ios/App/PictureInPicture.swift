// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import AVKit

/// Picture in Picture for the live picture: starts by itself when the app
/// goes to the background while the player is open.
@MainActor
final class PictureInPicture: NSObject {
    private var controller: AVPictureInPictureController?
    private var possibleObservation: NSKeyValueObservation?
    private unowned let core: TvCore

    init(layer: AVSampleBufferDisplayLayer, core: TvCore) {
        self.core = core
        super.init()
        guard AVPictureInPictureController.isPictureInPictureSupported() else { return }
        let source = AVPictureInPictureController.ContentSource(sampleBufferDisplayLayer: layer,
                                                                playbackDelegate: self)
        let controller = AVPictureInPictureController(contentSource: source)
        controller.delegate = self
        controller.canStartPictureInPictureAutomaticallyFromInline = true
        // Live TV: no skip buttons.
        controller.requiresLinearPlayback = true
        self.controller = controller
        possibleObservation = controller.observe(\.isPictureInPicturePossible, options: [.initial, .new]) {
            [weak core] controller, _ in
            let possible = controller.isPictureInPicturePossible
            Task { @MainActor in core?.pipPossible = possible }
        }
    }

    func start() { controller?.startPictureInPicture() }
    func stop() { controller?.stopPictureInPicture() }
    func playbackChanged() { controller?.invalidatePlaybackState() }
}

extension PictureInPicture: AVPictureInPictureSampleBufferPlaybackDelegate {
    nonisolated func pictureInPictureController(_ controller: AVPictureInPictureController,
                                                setPlaying playing: Bool) {
        MainActor.assumeIsolated { core.setPaused(!playing) }
    }

    nonisolated func pictureInPictureControllerTimeRangeForPlayback(
        _ controller: AVPictureInPictureController) -> CMTimeRange {
        CMTimeRange(start: .negativeInfinity, duration: .positiveInfinity)
    }

    nonisolated func pictureInPictureControllerIsPlaybackPaused(
        _ controller: AVPictureInPictureController) -> Bool {
        MainActor.assumeIsolated { core.status.paused }
    }

    nonisolated func pictureInPictureController(_ controller: AVPictureInPictureController,
                                                didTransitionToRenderSize newRenderSize: CMVideoDimensions) {}

    nonisolated func pictureInPictureController(_ controller: AVPictureInPictureController,
                                                skipByInterval skipInterval: CMTime,
                                                completion completionHandler: @escaping () -> Void) {
        completionHandler()
    }
}

extension PictureInPicture: AVPictureInPictureControllerDelegate {
    nonisolated func pictureInPictureControllerDidStartPictureInPicture(
        _ controller: AVPictureInPictureController) {
        // The app is free for other things meanwhile.
        MainActor.assumeIsolated { core.pipActive = true; core.presented = nil }
    }

    nonisolated func pictureInPictureControllerDidStopPictureInPicture(
        _ controller: AVPictureInPictureController) {
        MainActor.assumeIsolated {
            core.pipActive = false
            // Closed with its own button rather than brought back: stop.
            if core.presented == nil { core.stop() }
        }
    }

    nonisolated func pictureInPictureController(
        _ controller: AVPictureInPictureController,
        restoreUserInterfaceForPictureInPictureStopWithCompletionHandler completionHandler: @escaping (Bool) -> Void) {
        MainActor.assumeIsolated {
            core.presented = core.channels.first { $0.id == core.status.currentChannel }
        }
        completionHandler(true)
    }
}
