// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/stream.h>

#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

#include <functional>
#include <memory>
#include <optional>

class StreamBroker;
class StreamLease;

// What to record from: resolved from a channel key when a recording starts.
struct RecordingSource
{
    satip::Stream::Options options;
    QList<satip::Stream::Options> fallbacks; // other servers to try
    satip::TuneRequest tune;
    QString channelName;
};

struct Recording
{
    enum class State { Scheduled, Recording, Done, Failed, Missed };

    QString id;
    QString channelKey;
    QString channelName;
    QString title;
    QString description;
    QDateTime start; // UTC, without padding
    QDateTime end;
    int padBefore = 0; // seconds
    int padAfter = 0;
    int part = 1; // goes up when it had to go on elsewhere, as another recording
    State state = State::Scheduled;
    QString file; // the first one, if there are several (player/parts.h)
    QString error;
    qint64 bytes = 0;

    QDateTime recordFrom() const { return start.addSecs(-padBefore); }
    QDateTime recordUntil() const { return end.addSecs(padAfter); }
};

// Scheduled and running recordings. Each one takes a lease from the broker,
// so it shares the session when live TV is on the same transponder. Runs only
// while the app runs.
class Recorder : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList recordings READ recordings NOTIFY changed)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY changed)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(int padBefore READ padBeforeMinutes WRITE setPadBeforeMinutes NOTIFY folderChanged)
    Q_PROPERTY(int padAfter READ padAfterMinutes WRITE setPadAfterMinutes NOTIFY folderChanged)

public:
    using Resolver = std::function<std::optional<RecordingSource>(const QString &channelKey)>;

    // An empty storePath keeps the list in memory only (tests).
    Recorder(StreamBroker *broker, Resolver resolver, const QString &storePath, QObject *parent = nullptr);
    ~Recorder() override;

    QVariantList recordings() const;
    int activeCount() const;
    const QList<Recording> &list() const { return m_list; }
    // When the next planned recording begins, with its padding; invalid without one.
    QDateTime nextStart() const;

    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);
    int padBeforeMinutes() const { return m_padBefore / 60; }
    void setPadBeforeMinutes(int minutes);
    int padAfterMinutes() const { return m_padAfter / 60; }
    void setPadAfterMinutes(int minutes);

    // Times in UTC. Returns the id, or empty when it overlaps the same
    // channel's recording already planned.
    QString schedule(const QString &channelKey, const QString &channelName, const QString &title,
                     const QString &description, const QDateTime &start, const QDateTime &end, bool pad = true);
    Q_INVOKABLE void stop(const QString &id);
    // Removes it from the list; with deleteFile also the recording.
    Q_INVOKABLE void remove(const QString &id, bool deleteFile);
    // A complete copy was made at file: it joins the list.
    bool copied(const QString &id, const QString &file);
    // A complete copy was made at file: that becomes the recording, and the old one goes.
    bool moved(const QString &id, const QString &file);
    Q_INVOKABLE bool rename(const QString &id, const QString &name);
    // Tries a recording that is waiting for a tuner again at once.
    Q_INVOKABLE void retry(const QString &id);
    Q_INVOKABLE bool isRecording(const QString &channelKey) const;
    Q_INVOKABLE QString recordingId(const QString &channelKey) const;

    // The size at which a recording goes on in another file; for tests.
    void setFileLimit(qint64 bytes) { m_fileLimit = bytes; }

    // Checks the schedule; normally driven by a timer, public for tests.
    void check(const QDateTime &now = QDateTime::currentDateTimeUtc());

signals:
    void changed();
    void folderChanged();
    // A recording cannot get a tuner; holders use the server's tuners.
    void conflict(const QString &id, const QString &title, const QStringList &holders);
    void message(const QString &text);

private:
    struct Active
    {
        QPointer<StreamLease> lease;
        std::unique_ptr<QFile> file; // the part written to
        qint64 limit = 0; // of its size, 0 for none
        int part = 1;
        QDateTime lastTry;
        QDateTime lastData; // the last packets written
        bool conflictReported = false;
    };

    Recording *find(const QString &id);
    void begin(Recording &r);
    void finish(Recording &r, Recording::State state, const QString &error = {});
    void drain();
    bool write(Active &a, Recording &r, const QByteArray &data);
    // Goes on in the usable folder, as a recording of its own in the list.
    void continueElsewhere(const QString &id);
    QString usableFolder() const;
    void writeSidecar(const Recording &r) const;
    QString fileNameFor(const Recording &r) const;
    void load();
    void save() const;

    StreamBroker *m_broker;
    Resolver m_resolver;
    QString m_storePath;
    QString m_folder;
    int m_padBefore = 120;
    int m_padAfter = 300;
    QList<Recording> m_list;
    QHash<QString, std::shared_ptr<Active>> m_active;
    qint64 m_fileLimit = 0; // 0 by the drive
    QTimer m_checkTimer;
    QTimer m_drainTimer;
};
