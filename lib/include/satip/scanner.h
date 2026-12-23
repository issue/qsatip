// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/error.h>
#include <satip/satip_export.h>
#include <satip/signalstatus.h>
#include <satip/tunerequest.h>

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <memory>
#include <optional>

namespace satip {

// Centre frequencies to walk for a terrestrial or cable band scan.
struct SATIP_EXPORT BandPlan
{
    struct Channel
    {
        double frequencyMhz = 0;
        double bandwidthMhz = 8;
    };
    QList<Channel> channels;

    // VHF III 177.5-226.5 MHz in 7 MHz steps (optional) and UHF 474-690 MHz in 8 MHz steps.
    static BandPlan europe(bool vhf = true);
    // From first to last in steps; all with the same bandwidth.
    static BandPlan range(double firstMhz, double lastMhz, double stepMhz, double bandwidthMhz);
};

// One audio, subtitle or teletext stream of a service.
struct SATIP_EXPORT ScanStream
{
    quint16 pid = 0;
    QString codec;
    QString language;
    bool audioDescription = false;
};

struct SATIP_EXPORT ScanService
{
    enum class Kind { Tv, Radio, Data };

    quint16 originalNetworkId = 0;
    quint16 transportStreamId = 0;
    quint16 serviceId = 0;
    QString networkName;
    QString name;
    QString provider;
    quint8 serviceType = 0;
    Kind kind = Kind::Data;
    bool hd = false;
    bool scrambled = false;
    std::optional<int> lcn;

    quint16 pmtPid = 0;
    quint16 pcrPid = 0x1fff;
    quint16 videoPid = 0;
    QString videoCodec;
    QList<ScanStream> audio;
    QList<ScanStream> subtitles;
    QList<ScanStream> teletext;

    // The transponder with the PIDs of this service (PAT, PMT and its streams).
    TuneRequest tune;

    QList<quint16> pids() const;
    QJsonObject toJson() const;
    static std::optional<ScanService> fromJson(const QJsonObject &o);
};

struct SATIP_EXPORT ScanTransponder
{
    TuneRequest tune; // without PIDs
    quint16 originalNetworkId = 0;
    quint16 transportStreamId = 0;
    quint16 networkId = 0;
    QString networkName;
    int level = 0;   // 0-255, as reported
    int quality = 0; // 0-15
    int services = 0;
    // From the NIT's satellite delivery descriptor: tenths of a degree, east positive.
    std::optional<int> orbitalPosition;

    QJsonObject toJson() const;
    static std::optional<ScanTransponder> fromJson(const QJsonObject &o);
};

struct SATIP_EXPORT ChannelList
{
    QDateTime created;
    QString server; // UUID or host the list was scanned on
    QList<ScanTransponder> transponders;
    QList<ScanService> services;

    // Services ordered by LCN, those without one after them by name.
    void sort();

    QByteArray toJson() const;
    static std::optional<ChannelList> fromJson(const QByteArray &json, QString *error = nullptr);
    // Extended M3U with rtsp://host:port/?query URLs.
    QByteArray toM3u(const QString &host, int rtspPort = 554, bool includeScrambled = true) const;
};

// One thing to tune during a scan: the variants are tried in order until one
// locks (DVB-T2, then DVB-T on the same frequency, for instance).
struct SATIP_EXPORT ScanTarget
{
    QList<TuneRequest> variants;
    // Once a target of a group finds a transponder, the other targets of the
    // group are skipped (satellite detection: one position per input).
    QString group;
};

class ScanTables;
// Satellite detection: for each input, a target per position with a few of
// its transponders; the inputs are the groups. Positions in tenths of a
// degree, east positive, tried in the order given.
SATIP_EXPORT QList<ScanTarget> satelliteDetectionTargets(const ScanTables &tables, const QList<int> &sources,
                                                         const QList<int> &positions, int perPosition = 3);
// The positions satellite detection tries by default: the common ones in Europe.
SATIP_EXPORT QList<int> commonSatellitePositions();
// Targets from table entries; DVB-T entries also try T2 on the same frequency.
SATIP_EXPORT QList<ScanTarget> tableTargets(const QList<struct ScanTableEntry> &entries);

SATIP_EXPORT QList<ScanTarget> terrestrialTargets(const BandPlan &plan, bool dvbt2 = true, bool dvbt = true);
// Cable band scan: every symbol rate and modulation on every channel.
SATIP_EXPORT QList<ScanTarget> cableTargets(const BandPlan &plan, const QList<int> &symbolRates,
                                            const QList<Modulation> &modulations);

// Scans transponders over one RTSP session and reads their services from
// the PSI/SI tables. Lock is taken from RTCP, so the server must send it.
class SATIP_EXPORT Scanner : public QObject
{
    Q_OBJECT
public:
    struct Options
    {
        QString host;
        quint16 rtspPort = 554;
        int lockTimeoutMs = 0;      // 0: 2 s terrestrial and cable, 3 s satellite
        int tablesTimeoutMs = 8000; // after lock
        // Queue the transport streams the NIT names. Off by default for
        // terrestrial, where a band scan finds them anyway.
        std::optional<bool> followNit;
        bool nitOther = true;
        int requestTimeoutMs = 5000;
    };

    explicit Scanner(const Options &options, QObject *parent = nullptr);
    ~Scanner() override;

    void start(const QList<ScanTarget> &targets);
    void cancel();
    bool isRunning() const;

    // Found so far, and the whole result once finished.
    ChannelList result() const;

signals:
    void progress(int done, int total);
    void tuning(const satip::TuneRequest &request);
    void signalStatusChanged(const satip::SignalStatus &status);
    void transponderFound(const satip::ScanTransponder &transponder);
    void serviceFound(const satip::ScanService &service);
    void finished(bool cancelled);
    void failed(const satip::Error &error);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

}
