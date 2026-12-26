// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/scanner.h>
#include <satip/scantables.h>

#include <QObject>
#include <QPointer>
#include <QTemporaryDir>
#include <QVariantMap>

#include <memory>

// A channel scan on the current server, for the scan dialog.
class ScanController : public QObject
{
    Q_OBJECT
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
    Q_PROPERTY(int quality READ quality NOTIFY progressChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY progressChanged)
    // Satellite position per input (src) from 1, in tenths of a degree east;
    // null where unused. Four inputs by default; more for servers that map
    // higher src numbers (rotor, Unicable).
    Q_PROPERTY(QVariantList antenna READ antenna NOTIFY antennaChanged)
    Q_PROPERTY(bool detecting READ detecting NOTIFY stateChanged)
    // Where the tuning tables come from, and an update in progress.
    Q_PROPERTY(QString tablesInfo READ tablesInfo NOTIFY tablesChanged)
    Q_PROPERTY(bool updatingTables READ updatingTables NOTIFY tablesChanged)
    // Updating runs curl and tar, which iOS doesn't allow.
    Q_PROPERTY(bool canUpdateTables READ canUpdateTables CONSTANT)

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
    int quality() const { return m_quality; }
    bool locked() const { return m_locked; }

    QVariantList antenna() const;
    Q_INVOKABLE void setAntenna(int src, const QVariant &orbital);
    Q_INVOKABLE void setInputCount(int count);
    bool detecting() const { return running() && m_detecting; }

    // From the tuning tables: {orbital, name, satellites} east to west.
    Q_INVOKABLE QVariantList satellitePositions() const;
    // Countries with regions for "dvbt" or "dvbc": {code, name}, by name.
    Q_INVOKABLE QVariantList countries(const QString &system) const;
    // The regions of a country: {file, name}.
    Q_INVOKABLE QVariantList regions(const QString &system, const QString &country) const;
    // The country of the system language, if the tables have it.
    Q_INVOKABLE QString defaultCountry(const QString &system) const;
    Q_INVOKABLE static QString positionName(int orbital);

    QString tablesInfo() const;
    bool updatingTables() const { return m_updatingTables; }
    bool canUpdateTables() const { return QT_CONFIG(process); }
    // Downloads the latest dtv-scan-tables into the app data folder.
    Q_INVOKABLE void updateTables();

    // Which satellite each input receives; the result goes to the antenna setup.
    Q_INVOKABLE bool detectSatellites(const QVariantList &inputs);

    // system: "dvbt", "dvbc" or "dvbs". Options:
    //   dvbt: region (a table file) or vhf (bool) for a band scan, t2 and t (bool, both by default)
    //   dvbc: region, or frequency (MHz, 0 for a band scan), symbolRate (kSym/s), modulation ("256qam")
    //   dvbs: src, and the transponders of the position set for it, or frequency (MHz),
    //         polarization ("h"/"v"), symbolRate
    Q_INVOKABLE bool start(const QString &system, const QVariantMap &options);
    Q_INVOKABLE void cancel();
    // Hand the result to the channel list, or drop it.
    Q_INVOKABLE void save();
    Q_INVOKABLE void discard();

    satip::ChannelList result() const { return m_result; }
    const satip::ScanTables &tables() const { return m_tables; }

signals:
    void stateChanged();
    void systemsChanged();
    void progressChanged();
    void foundChanged();
    // A scan is about to use the tuner: stop playing.
    void aboutToStart();
    void saveRequested(const satip::ChannelList &list);
    void errorOccurred(const QString &message);
    void antennaChanged();
    void tablesChanged();
    // src -> orbital for the inputs that received something.
    void detectionFinished(const QVariantMap &found);

private:
    void clearFound();
    void connectScanner();
    static QStringList tableRoots();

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
    int m_quality = 0;
    bool m_locked = false;
    bool m_detecting = false;
    bool m_updatingTables = false;
    std::unique_ptr<QTemporaryDir> m_tablesDir;
    QString m_tablesMessage;
    satip::ScanTables m_tables;
};
