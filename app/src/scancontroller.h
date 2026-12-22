// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/scanner.h>

#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// A channel scan on the current server, for the scan dialog.
class ScanController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by TvController")
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY stateChanged)
    Q_PROPERTY(QStringList systems READ systems NOTIFY systemsChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString status READ status NOTIFY progressChanged)
    Q_PROPERTY(int tvCount READ tvCount NOTIFY foundChanged)
    Q_PROPERTY(int radioCount READ radioCount NOTIFY foundChanged)
    Q_PROPERTY(int transponderCount READ transponderCount NOTIFY foundChanged)
    Q_PROPERTY(QStringList found READ found NOTIFY foundChanged)
    Q_PROPERTY(int level READ level NOTIFY progressChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY progressChanged)

public:
    explicit ScanController(QObject *parent = nullptr);
    ~ScanController() override;

    // The server to scan and what its tuners can do ("dvbt", "dvbc", "dvbs").
    void setServer(const QString &host, quint16 rtspPort, const QStringList &systems);

    bool running() const { return m_scanner && m_scanner->isRunning(); }
    bool hasResult() const { return m_hasResult; }
    QStringList systems() const { return m_systems; }
    double progress() const { return m_progress; }
    QString status() const { return m_status; }
    int tvCount() const { return m_tv; }
    int radioCount() const { return m_radio; }
    int transponderCount() const { return m_transponders; }
    QStringList found() const { return m_found; }
    int level() const { return m_level; }
    bool locked() const { return m_locked; }

    // system: "dvbt", "dvbc" or "dvbs". Options:
    //   dvbt: vhf (bool), t2 and t (bool, both by default)
    //   dvbc: frequency (MHz, 0 for a band scan), symbolRate (kSym/s), modulation ("256qam")
    //   dvbs: src, frequency (MHz), polarization ("h"/"v"), symbolRate
    Q_INVOKABLE bool start(const QString &system, const QVariantMap &options);
    Q_INVOKABLE void cancel();
    // Hand the result to the channel list, or drop it.
    Q_INVOKABLE void save();
    Q_INVOKABLE void discard();

    satip::ChannelList result() const { return m_result; }

signals:
    void stateChanged();
    void systemsChanged();
    void progressChanged();
    void foundChanged();
    // A scan is about to use the tuner: stop playing.
    void aboutToStart();
    void saveRequested(const satip::ChannelList &list);
    void errorOccurred(const QString &message);

private:
    void clearFound();

    QString m_host;
    quint16 m_rtspPort = 554;
    QStringList m_systems;
    QPointer<satip::Scanner> m_scanner;
    satip::ChannelList m_result;
    bool m_hasResult = false;
    double m_progress = 0;
    QString m_status;
    int m_tv = 0;
    int m_radio = 0;
    int m_transponders = 0;
    QStringList m_found;
    int m_level = 0;
    bool m_locked = false;
};
