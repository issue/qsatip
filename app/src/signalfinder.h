// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/scanner.h>
#include <satip/scantables.h>
#include <satip/si.h>
#include <satip/stream.h>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

// Points a dish: stays on one transponder of a satellite and shows how well
// the server receives it.
class SignalFinder : public QObject
{
    Q_OBJECT

public:
    enum class Phase {
        Idle,
        Waiting,  // for the server
        Nothing,
        Signal,   // some level, but no lock
        Found,
        Past,     // it was found, and is lost again
        Checking, // which satellite it is
        Checked,  // the answer to that
        Other,    // locked, but on another satellite
    };
    Q_ENUM(Phase)

    using Tables = std::function<satip::ScanTables()>;
    explicit SignalFinder(Tables tables, QObject *parent = nullptr);
    ~SignalFinder() override;

    // Another server ends it.
    void setServer(const QString &host, quint16 rtspPort);

    // The transponders of a position, the ones likely to be on air first.
    QList<satip::TuneRequest> transponders(int orbital, int src = 1) const;
    static QString transponderName(const satip::TuneRequest &tune, int orbital);
    // "Astra 19.2°E"
    QString satelliteName(int orbital) const;

    bool start(int src, int orbital, int transponder);
    void stop();
    // Lets go of the tuner and keeps the best level, as while the app is in the background.
    void setPaused(bool paused);
    void resetBest();
    // Tries the known satellites on this input, the nearest first.
    void check();

    bool running() const { return m_running; }
    bool checking() const { return !m_scanner.isNull(); }
    double checkProgress() const { return m_checkProgress; }
    Phase phase() const;
    // What to do now, for the user.
    QString title() const;
    QString text() const;
    QString satellite() const { return satelliteName(m_orbital); }
    QString transponder() const { return transponderName(m_tune, m_orbital); }
    int input() const { return m_tune.src.value_or(1); }

    // In percent.
    int level() const { return m_level; }
    int quality() const { return m_quality; }
    int best() const { return m_best; }
    // Whether the server says anything; some don't before the tuner locks.
    bool reported() const { return m_level > 0 || m_quality > 0; }
    // On the satellite asked for, as far as known.
    bool found() const { return m_locked && !otherSatellite(); }

    int reconnectMs = 2000;
    int silentMs = 12000;    // without a report: connect again
    int checkLockMs = 0;     // per transponder; 0 for the scanner's own
    int checkResultMs = 30000;

signals:
    void changed();
    // The tuner is needed: stop playing.
    void aboutToStart();

private:
    void open();
    void closeStream();
    void onStatus(const satip::SignalStatus &status);
    void onLock(bool locked);
    void onCheckFinished(bool cancelled);
    void clearCheck();
    bool otherSatellite() const;

    Tables m_tables;
    QString m_host;
    quint16 m_rtspPort = 554;
    bool m_running = false;
    bool m_paused = false;
    int m_orbital = 0;
    satip::TuneRequest m_tune;

    QPointer<satip::Stream> m_stream;
    std::unique_ptr<satip::si::Decoder> m_decoder;
    std::optional<quint16> m_transportStream;
    // From the NIT of what is locked.
    std::optional<int> m_received;
    satip::Error m_error;
    bool m_answered = false;
    QTimer m_reconnect;
    QTimer m_silence;

    int m_level = 0;
    int m_quality = 0;
    int m_best = 0;
    bool m_locked = false;
    bool m_wasFound = false;

    QPointer<satip::Scanner> m_scanner;
    double m_checkProgress = 0;
    struct CheckResult
    {
        bool signal = false;
        std::optional<int> orbital;
        std::optional<int> level; // when it was made
    };
    std::optional<CheckResult> m_check;
    QTimer m_checkExpiry;
};
