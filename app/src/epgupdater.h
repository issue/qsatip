// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/si.h>
#include <satip/stream.h>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <memory>
#include <optional>

class EpgStore;

// Visits transponders one after the other and collects their EIT, for a
// programme guide without zapping.
class EpgUpdater : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString status READ status NOTIFY progressChanged)

public:
    struct Target
    {
        satip::Stream::Options options;
        satip::TuneRequest tune; // without PIDs
        QString label;
    };

    explicit EpgUpdater(EpgStore *epg, QObject *parent = nullptr);
    ~EpgUpdater() override;

    void start(const QList<Target> &targets);
    Q_INVOKABLE void cancel();

    bool running() const { return m_running; }
    double progress() const { return m_targets.isEmpty() ? 0 : double(m_index) / m_targets.size(); }
    QString status() const { return m_status; }

    // Per transponder: at most this long, and done earlier once nothing new comes.
    static constexpr int MaxDwellMs = 40000;
    static constexpr int QuietMs = 8000;
    static constexpr int NoDataMs = 8000;

signals:
    void runningChanged();
    void progressChanged();
    void finished(int events);
    // The PAT and SDT of a visited transponder, as the query of its tune request.
    void tablesSeen(const QString &query, const satip::si::Pat &pat, const satip::si::Sdt &sdt);

private:
    void next();
    void openCurrent();
    void tick();
    void closeStream();

    EpgStore *m_epg;
    QList<Target> m_targets;
    int m_index = 0;
    bool m_running = false;
    QString m_status;
    QPointer<satip::Stream> m_stream;
    std::unique_ptr<satip::si::Decoder> m_decoder;
    QTimer m_timer;
    QElapsedTimer m_since;
    QElapsedTimer m_sinceNew;
    bool m_gotData = false;
    std::optional<satip::si::Pat> m_pat;
    std::optional<satip::si::Sdt> m_sdt;
    int m_events = 0;
};
