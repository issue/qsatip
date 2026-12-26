// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import BackgroundTasks
import UIKit

/// Lets work the user started go on after leaving the app, from iOS 26. iOS
/// shows its progress and can stop it.
@MainActor
final class BackgroundWork {
    /// Whether iOS lets the work go on right now.
    private(set) var granted = false {
        didSet { if granted != oldValue { changed() } }
    }

    private let name: String
    private let progress: () -> (done: Double, status: String)
    private let changed: () -> Void
    private let stop: () -> Void
    private var identifier: String?
    private var task: BGTask?
    private var timer: Timer?

    /// `name` is listed in BGTaskSchedulerPermittedIdentifiers, with ".*".
    init(name: String, progress: @escaping () -> (done: Double, status: String),
         changed: @escaping () -> Void, stop: @escaping () -> Void) {
        self.name = name
        self.progress = progress
        self.changed = changed
        self.stop = stop
    }

    func begin(title: String) {
        guard #available(iOS 26.0, *), identifier == nil, let bundle = Bundle.main.bundleIdentifier else { return }
        // An identifier can only be registered once, so each run has its own.
        let id = "\(bundle).\(name).\(UUID().uuidString)"
        let registered = BGTaskScheduler.shared.register(forTaskWithIdentifier: id, using: .main) { [weak self] task in
            MainActor.assumeIsolated {
                guard let self, let task = task as? BGContinuedProcessingTask, self.identifier == id else {
                    return task.setTaskCompleted(success: true)
                }
                self.run(task, title: title)
            }
        }
        guard registered else { return }
        identifier = id
        let request = BGContinuedProcessingTaskRequest(identifier: id, title: title, subtitle: progress().status)
        request.strategy = .fail
        do {
            try BGTaskScheduler.shared.submit(request)
        } catch {
            NSLog("No background time for %@: %@", name, "\(error)")
            identifier = nil
        }
    }

    func end() {
        guard let identifier else { return }
        self.identifier = nil
        timer?.invalidate()
        timer = nil
        if let task {
            // The server hears that the session ends before iOS stops the app.
            DispatchQueue.main.asyncAfter(deadline: .now() + 1) { task.setTaskCompleted(success: true) }
        } else {
            BGTaskScheduler.shared.cancel(taskRequestWithIdentifier: identifier)
        }
        task = nil
        granted = false
    }

    @available(iOS 26.0, *)
    private func run(_ task: BGContinuedProcessingTask, title: String) {
        self.task = task
        task.progress.totalUnitCount = 1000
        task.expirationHandler = { [weak self] in
            DispatchQueue.main.async {
                MainActor.assumeIsolated { self?.expired(task) }
            }
        }
        let report = { [weak self] in
            guard let self else { return }
            let (done, status) = self.progress()
            task.progress.completedUnitCount = Int64(done * 1000)
            if task.subtitle != status { task.updateTitle(title, subtitle: status) }
        }
        report()
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { _ in
            MainActor.assumeIsolated { report() }
        }
        granted = true
    }

    /// iOS needs the resources, or the user cancelled it in iOS's display.
    private func expired(_ expired: BGTask) {
        guard task === expired else { return }
        // With the app open the work can go on without iOS's help.
        if UIApplication.shared.applicationState != .active { stop() }
        end()
    }
}
