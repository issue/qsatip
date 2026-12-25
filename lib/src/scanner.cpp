// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/scanner.h>
#include <satip/scantables.h>

#include <satip/si.h>
#include <satip/stream.h>

#include "logging.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <cmath>

namespace satip {

namespace {

// Lock reported for an old frequency is not taken for the new one before this.
constexpr int SettleMs = 300;
constexpr int StatusWaitMs = 1500;

bool sameFrequency(const TuneRequest &a, const TuneRequest &b)
{
    return a.freq && b.freq && std::abs(*a.freq - *b.freq) < 1.0;
}

// Transponders that are the same for scanning purposes.
QString transponderKey(const TuneRequest &r)
{
    QString family = QStringLiteral("?");
    if (r.msys)
        family = isSatellite(*r.msys) ? QStringLiteral("s") : isCable(*r.msys) ? QStringLiteral("c") : QStringLiteral("t");
    return QStringLiteral("%1/%2/%3/%4")
        .arg(family)
        .arg(r.src.value_or(0))
        .arg(qRound(r.freq.value_or(0)))
        .arg(r.pol ? toQueryValue(*r.pol) : QString());
}

TuneRequest withoutPids(TuneRequest r)
{
    r.pids.reset();
    r.addpids.reset();
    r.delpids.reset();
    return r;
}

ScanStream scanStream(const si::ElementaryStream &es)
{
    return {es.pid, es.codec, es.language, es.audioType == 3};
}

}

struct Scanner::Private
{
    enum class Phase { Idle, Tuning, WaitLock, WaitTables };

    Scanner *q;
    Options options;
    QPointer<Stream> stream;
    std::shared_ptr<si::Decoder> decoder;
    QTimer timer;

    QList<ScanTarget> queue;
    int done = 0;
    ScanTarget current;
    int variant = 0;
    TuneRequest tuned; // without PIDs
    Phase phase = Phase::Idle;
    QElapsedTimer sinceTune;
    std::optional<SignalStatus> lastStatus;
    bool locked = false;
    quint64 tuneSerial = 0;

    // Tables of the current transponder.
    std::optional<si::Pat> pat;
    QHash<quint16, si::Pmt> pmts;
    std::optional<si::Sdt> sdt;
    std::optional<si::Nit> nitActual;
    QList<si::Nit> nitOther;
    bool pmtPidsAdded = false;
    QList<quint16> pmtQueue; // PMT PIDs not requested yet
    QList<quint16> pmtBatch; // the ones requested now

    QSet<QString> scannedKeys;
    QSet<quint32> scannedStreams; // onid << 16 | tsid
    ChannelList list;

    explicit Private(Scanner *scanner, const Options &o) : q(scanner), options(o)
    {
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, q, [this] { onTimeout(); });
    }

    bool followNit() const
    {
        if (options.followNit)
            return *options.followNit;
        return !(tuned.msys && isTerrestrial(*tuned.msys));
    }

    int lockTimeout() const
    {
        if (options.lockTimeoutMs > 0)
            return options.lockTimeoutMs;
        return tuned.msys && isSatellite(*tuned.msys) ? 3000 : 2000;
    }

    void makeDecoder()
    {
        si::Decoder::Callbacks cb;
        cb.pat = [this](const si::Pat &p) {
            pat = p;
            onLockEvidence(true);
            addPmtPids();
            checkComplete();
        };
        cb.pmt = [this](const si::Pmt &p) {
            pmts.insert(p.programNumber, p);
            if (!pmtQueue.isEmpty() && batchDone()) {
                requestPmts();
                if (phase == Phase::WaitTables)
                    timer.start(options.tablesTimeoutMs);
            }
            checkComplete();
        };
        cb.sdt = [this](const si::Sdt &s) {
            if (s.actual)
                sdt = s;
            checkComplete();
        };
        cb.nit = [this](const si::Nit &n) {
            if (n.actual)
                nitActual = n;
            else
                nitOther << n;
            checkComplete();
        };
        si::Decoder::Options o;
        o.eit = false;
        o.time = false;
        o.nitOther = options.nitOther;
        decoder = std::make_shared<si::Decoder>(cb, o);
    }

    void start(const QList<ScanTarget> &targets)
    {
        cancelStream();
        queue = targets;
        done = 0;
        scannedKeys.clear();
        scannedStreams.clear();
        list = ChannelList{};
        list.created = QDateTime::currentDateTimeUtc();
        list.server = options.host;
        next();
    }

    void next()
    {
        timer.stop();
        if (queue.isEmpty()) {
            finish(false);
            return;
        }
        current = queue.takeFirst();
        variant = 0;
        tune();
    }

    void tune()
    {
        while (variant < current.variants.size()
               && scannedKeys.contains(transponderKey(current.variants.at(variant)))) {
            ++variant;
        }
        if (variant >= current.variants.size()) {
            ++done;
            emit q->progress(done, done + int(queue.size()));
            next();
            return;
        }
        tuned = withoutPids(current.variants.at(variant));
        resetTables();
        phase = Phase::Tuning;
        TuneRequest request = tuned;
        request.pids = PidList::of({si::Pid::Pat, si::Pid::Nit, si::Pid::Sdt});
        emit q->tuning(tuned);
        qCDebug(lcScan) << "tuning" << tuned.toQuery();

        if (!stream) {
            Stream::Options so;
            so.transport = Stream::Transport::RtpUnicast;
            so.host = options.host;
            so.rtspPort = options.rtspPort;
            so.requestTimeoutMs = options.requestTimeoutMs;
            stream = new Stream(so, q);
            QObject::connect(stream, &Stream::stateChanged, q, [this](Stream::State s) { onStreamState(s); });
            QObject::connect(stream, &Stream::retuned, q, [this] { onTuned(); });
            QObject::connect(stream, &Stream::readyRead, q, [this] { onData(); });
            QObject::connect(stream, &Stream::signalStatusChanged, q, [this](const SignalStatus &s) { onStatus(s); });
            QObject::connect(stream, &Stream::errorOccurred, q, [this](const Error &e) { onError(e); });
            stream->open(request);
        } else {
            stream->retune(request);
        }
        // A server that never answers is caught by the request timeout; this is a backstop.
        timer.start(options.requestTimeoutMs + 2000);
    }

    void resetTables()
    {
        makeDecoder();
        pat.reset();
        pmts.clear();
        sdt.reset();
        nitActual.reset();
        nitOther.clear();
        pmtPidsAdded = false;
        pmtQueue.clear();
        pmtBatch.clear();
        locked = false;
        lastStatus.reset();
    }

    void onStreamState(Stream::State s)
    {
        if (s == Stream::State::Playing && phase == Phase::Tuning)
            onTuned();
        else if (s == Stream::State::Failed && phase != Phase::Idle) {
            const Error e = stream ? stream->lastError() : Error{};
            cancelStream();
            phase = Phase::Idle;
            emit q->failed(e);
            emit q->finished(false);
        }
    }

    void onError(const Error &e)
    {
        // A failed retune leaves the old tuning playing; skip this variant.
        if (phase == Phase::Tuning && stream && stream->state() == Stream::State::Playing) {
            qCDebug(lcScan) << "retune failed:" << e.message;
            giveUpVariant();
        }
    }

    void onTuned()
    {
        if (phase != Phase::Tuning)
            return;
        if (stream)
            stream->readAll(); // data of the previous transponder
        resetTables();
        sinceTune.start();
        ++tuneSerial;
        phase = Phase::WaitLock;
        timer.start(lockTimeout());
    }

    void onData()
    {
        if (!stream)
            return;
        const QByteArray data = stream->readAll();
        if (phase != Phase::WaitLock && phase != Phase::WaitTables)
            return;
        // The last table tunes to the next transponder, which replaces the decoder.
        const auto running = decoder;
        running->feed(data);
    }

    void onStatus(const SignalStatus &s)
    {
        emit q->signalStatusChanged(s);
        if (phase != Phase::WaitLock && phase != Phase::WaitTables)
            return;
        // Only status for the frequency asked for counts, or any after a moment
        // when the server does not say the frequency.
        const bool forThis = s.tuning.freq ? sameFrequency(s.tuning, tuned) : sinceTune.elapsed() >= SettleMs;
        if (!forThis)
            return;
        const bool first = !lastStatus;
        lastStatus = s;
        if (s.lock)
            onLockEvidence(false);
        if (first)
            checkComplete();
    }

    // Lock from RTCP, or a PAT: some tuners report data without the lock flag.
    void onLockEvidence(bool fromPat)
    {
        if (phase != Phase::WaitLock || (!fromPat && sinceTune.elapsed() < SettleMs / 2))
            return;
        locked = true;
        phase = Phase::WaitTables;
        timer.start(options.tablesTimeoutMs);
        qCDebug(lcScan) << "lock on" << tuned.toQuery();
    }

    void addPmtPids()
    {
        if (pmtPidsAdded || !pat || !stream || phase == Phase::Tuning)
            return;
        pmtPidsAdded = true;
        for (const si::Pat::Program &p : pat->programs) {
            if (!pmtQueue.contains(p.pmtPid))
                pmtQueue << p.pmtPid;
        }
        requestPmts();
    }

    // Servers take up to about 32 PIDs, and a cable transponder can carry
    // more programs than that: the PMTs come in batches.
    void requestPmts()
    {
        pmtBatch = pmtQueue.mid(0, 29);
        pmtQueue.remove(0, pmtBatch.size());
        TuneRequest request = tuned;
        request.pids = PidList::of(QList<quint16>{si::Pid::Pat, si::Pid::Nit, si::Pid::Sdt} + pmtBatch);
        stream->retune(request);
    }

    bool batchDone() const
    {
        for (const si::Pat::Program &p : pat->programs) {
            if (pmtBatch.contains(p.pmtPid) && !pmts.contains(p.programNumber))
                return false;
        }
        return true;
    }

    void checkComplete()
    {
        if (phase != Phase::WaitTables || !pat || !sdt)
            return;
        // The signal values tell the better of two transmitters apart; RTCP
        // comes about once a second.
        if (!lastStatus && sinceTune.elapsed() < StatusWaitMs) {
            const quint64 serial = tuneSerial;
            QTimer::singleShot(StatusWaitMs - int(sinceTune.elapsed()), q, [this, serial] {
                if (serial == tuneSerial)
                    checkCompleteWithoutStatus();
            });
            return;
        }
        checkCompleteWithoutStatus();
    }

    void checkCompleteWithoutStatus()
    {
        if (phase != Phase::WaitTables || !pat || !sdt)
            return;
        for (const si::Pat::Program &p : pat->programs) {
            if (!pmts.contains(p.programNumber))
                return;
        }
        // The NIT has the LCNs and the other transponders. It comes at least
        // every 10 s; the tables timeout ends the wait for it.
        if (!nitActual)
            return;
        completeTransponder();
    }

    void onTimeout()
    {
        switch (phase) {
        case Phase::Tuning:
        case Phase::WaitLock:
            giveUpVariant();
            break;
        case Phase::WaitTables:
            if (pat || sdt)
                completeTransponder();
            else
                giveUpVariant();
            break;
        case Phase::Idle:
            break;
        }
    }

    void giveUpVariant()
    {
        qCDebug(lcScan) << "nothing on" << tuned.toQuery();
        ++variant;
        tune();
    }

    void completeTransponder()
    {
        timer.stop();
        phase = Phase::Idle;
        scannedKeys.insert(transponderKey(tuned));

        ScanTransponder tp;
        tp.tune = tuned;
        tp.transportStreamId = sdt ? sdt->transportStreamId : (pat ? pat->transportStreamId : 0);
        tp.originalNetworkId = sdt ? sdt->originalNetworkId : 0;
        if (nitActual) {
            tp.networkId = nitActual->networkId;
            tp.networkName = nitActual->networkName;
            // The position: from this stream's entry, or any satellite entry of the network.
            for (const si::TransportStream &ts : nitActual->transportStreams) {
                const auto *sat = std::get_if<si::SatelliteDelivery>(&ts.delivery);
                if (!sat)
                    continue;
                const bool own = ts.transportStreamId == tp.transportStreamId && ts.originalNetworkId == tp.originalNetworkId;
                if (own || !tp.orbitalPosition)
                    tp.orbitalPosition = sat->orbitalPosition;
                if (own)
                    break;
            }
        }
        if (lastStatus) {
            tp.level = lastStatus->level;
            tp.quality = lastStatus->quality;
        }

        const quint32 streamKey = quint32(tp.originalNetworkId) << 16 | tp.transportStreamId;
        const bool duplicate = tp.originalNetworkId && scannedStreams.contains(streamKey);
        if (duplicate)
            replaceIfBetter(tp);
        else {
            scannedStreams.insert(streamKey);
            addServices(tp);
            list.transponders << tp;
            emit q->transponderFound(tp);
        }
        if (followNit())
            queueFromNit();
        if (!current.group.isEmpty()) {
            const qsizetype before = queue.size();
            queue.removeIf([this](const ScanTarget &t) { return t.group == current.group; });
            done += int(before - queue.size());
        }

        ++done;
        emit q->progress(done, done + int(queue.size()));
        next();
    }

    // The same transport stream on another frequency (another transmitter):
    // keep the one with the better signal.
    void replaceIfBetter(const ScanTransponder &tp)
    {
        for (ScanTransponder &old : list.transponders) {
            if (old.originalNetworkId != tp.originalNetworkId || old.transportStreamId != tp.transportStreamId)
                continue;
            if (tp.quality > old.quality || (tp.quality == old.quality && tp.level > old.level)) {
                qCDebug(lcScan) << "better signal for" << tp.transportStreamId << "on" << tp.tune.toQuery();
                const TuneRequest base = tp.tune;
                const int services = old.services;
                old = tp;
                old.services = services;
                for (ScanService &s : list.services) {
                    if (s.originalNetworkId == tp.originalNetworkId && s.transportStreamId == tp.transportStreamId) {
                        const std::optional<PidList> pids = s.tune.pids;
                        s.tune = base;
                        s.tune.pids = pids;
                    }
                }
            }
            return;
        }
    }

    void addServices(ScanTransponder &tp)
    {
        QHash<quint16, int> lcns;
        if (nitActual) {
            for (const si::TransportStream &ts : nitActual->transportStreams) {
                if (ts.transportStreamId != tp.transportStreamId)
                    continue;
                for (const auto &l : ts.logicalChannels) {
                    if (l.visible && l.number > 0)
                        lcns.insert(l.serviceId, l.number);
                }
            }
        }

        QList<quint16> ids;
        if (sdt) {
            for (const si::Service &s : sdt->services)
                ids << s.serviceId;
        }
        if (pat) {
            for (const si::Pat::Program &p : pat->programs) {
                if (!ids.contains(p.programNumber))
                    ids << p.programNumber;
            }
        }

        for (quint16 id : ids) {
            ScanService s;
            s.originalNetworkId = tp.originalNetworkId;
            s.transportStreamId = tp.transportStreamId;
            s.serviceId = id;
            s.networkName = tp.networkName;
            if (sdt) {
                for (const si::Service &sv : sdt->services) {
                    if (sv.serviceId != id)
                        continue;
                    s.name = sv.name;
                    s.provider = sv.providerName;
                    s.serviceType = sv.serviceType;
                    s.scrambled = sv.freeCaMode;
                    s.hd = sv.isHd();
                    s.kind = sv.isTv() ? ScanService::Kind::Tv
                                       : sv.isRadio() ? ScanService::Kind::Radio : ScanService::Kind::Data;
                }
            }
            if (pat) {
                for (const si::Pat::Program &p : pat->programs) {
                    if (p.programNumber == id)
                        s.pmtPid = p.pmtPid;
                }
            }
            const auto pmt = pmts.constFind(id);
            if (pmt != pmts.constEnd()) {
                s.pcrPid = pmt->pcrPid;
                s.scrambled = s.scrambled || pmt->scrambled;
                for (const si::ElementaryStream &es : pmt->streams) {
                    switch (es.kind) {
                    case si::ElementaryStream::Kind::Video:
                        if (!s.videoPid) {
                            s.videoPid = es.pid;
                            s.videoCodec = es.codec;
                        }
                        break;
                    case si::ElementaryStream::Kind::Audio:
                        s.audio << scanStream(es);
                        break;
                    case si::ElementaryStream::Kind::Subtitles:
                        s.subtitles << scanStream(es);
                        break;
                    case si::ElementaryStream::Kind::Teletext:
                        s.teletext << scanStream(es);
                        break;
                    default:
                        break;
                    }
                }
                // Without a service descriptor, guess from the streams.
                if (s.serviceType == 0)
                    s.kind = s.videoPid ? ScanService::Kind::Tv
                                        : s.audio.isEmpty() ? ScanService::Kind::Data : ScanService::Kind::Radio;
            } else if (!s.pmtPid) {
                continue; // in the SDT but not on air
            }
            // Cable networks name unused slots ".", "..." and so on.
            if (!s.name.isEmpty() && s.name.trimmed().remove(u'.').isEmpty())
                continue;
            if (s.name.isEmpty())
                s.name = QStringLiteral("Service %1").arg(id);
            if (lcns.contains(id))
                s.lcn = lcns.value(id);
            s.tune = tp.tune;
            s.tune.pids = PidList::of(s.pids());
            list.services << s;
            ++tp.services;
            emit q->serviceFound(s);
        }
    }

    void queueFromNit()
    {
        QList<si::Nit> nits = nitOther;
        if (nitActual)
            nits.prepend(*nitActual);
        for (const si::Nit &nit : std::as_const(nits)) {
            for (const si::TransportStream &ts : nit.transportStreams) {
                if (scannedStreams.contains(quint32(ts.originalNetworkId) << 16 | ts.transportStreamId))
                    continue;
                std::optional<TuneRequest> r;
                if (const auto *s = std::get_if<si::SatelliteDelivery>(&ts.delivery))
                    r = si::toTuneRequest(*s, tuned.src.value_or(1));
                else if (const auto *c = std::get_if<si::CableDelivery>(&ts.delivery))
                    r = si::toTuneRequest(*c);
                else if (const auto *t = std::get_if<si::TerrestrialDelivery>(&ts.delivery))
                    r = si::toTuneRequest(*t);
                else if (const auto *t2 = std::get_if<si::T2Delivery>(&ts.delivery); t2 && !t2->centreFrequenciesHz.isEmpty())
                    r = si::toTuneRequest(*t2, t2->centreFrequenciesHz.first() / 1e6);
                if (!r || !r->freq || *r->freq <= 0)
                    continue;
                const QString key = transponderKey(*r);
                if (scannedKeys.contains(key))
                    continue;
                bool queued = false;
                for (const ScanTarget &t : std::as_const(queue)) {
                    for (const TuneRequest &v : t.variants)
                        queued = queued || transponderKey(v) == key;
                }
                if (!queued) {
                    qCDebug(lcScan) << "from NIT:" << r->toQuery();
                    queue << ScanTarget{{*r}, {}};
                }
            }
        }
    }

    void cancelStream()
    {
        timer.stop();
        if (stream) {
            Stream *s = stream;
            stream = nullptr;
            QObject::disconnect(s, nullptr, q, nullptr);
            // Tear down, then delete; the destructor waits only a moment.
            QObject::connect(s, &Stream::stateChanged, s, [s](Stream::State st) {
                if (st == Stream::State::Idle || st == Stream::State::Failed)
                    s->deleteLater();
            });
            QTimer::singleShot(3000, s, [s] { s->deleteLater(); });
            s->close();
        }
    }

    void finish(bool cancelled)
    {
        cancelStream();
        phase = Phase::Idle;
        list.sort();
        emit q->finished(cancelled);
    }
};

// ---- Band plans and targets ----

BandPlan BandPlan::europe(bool vhf)
{
    BandPlan plan;
    if (vhf) {
        for (int n = 5; n <= 12; ++n)
            plan.channels << Channel{177.5 + 7 * (n - 5), 7};
    }
    for (int n = 21; n <= 48; ++n)
        plan.channels << Channel{474.0 + 8 * (n - 21), 8};
    return plan;
}

BandPlan BandPlan::range(double firstMhz, double lastMhz, double stepMhz, double bandwidthMhz)
{
    BandPlan plan;
    if (stepMhz <= 0)
        return plan;
    for (double f = firstMhz; f <= lastMhz + 1e-6; f += stepMhz)
        plan.channels << Channel{f, bandwidthMhz};
    return plan;
}

QList<int> commonSatellitePositions()
{
    return {192, 130, 282, 235, 90, 160, 70, -8};
}

QList<ScanTarget> satelliteDetectionTargets(const ScanTables &tables, const QList<int> &sources,
                                            const QList<int> &positions, int perPosition)
{
    // Long-lived transponders first (Das Erste HD and ZDF HD on Astra);
    // otherwise some spread over the table, as entries go stale.
    static const QHash<int, QList<std::pair<double, Polarization>>> preferred{
        {192, {{11493.75, Polarization::Horizontal}, {11361.75, Polarization::Horizontal}}},
    };
    QList<ScanTarget> targets;
    for (int src : sources) {
        for (int orbital : positions) {
            const QList<ScanTableEntry> all = tables.satelliteEntries(orbital, src);
            if (all.isEmpty())
                continue;
            QList<TuneRequest> picks;
            auto add = [&picks, perPosition](const TuneRequest &r) {
                if (picks.size() >= perPosition)
                    return;
                for (const TuneRequest &p : std::as_const(picks)) {
                    if (qAbs(p.freq.value_or(0) - r.freq.value_or(0)) < 1 && p.pol == r.pol)
                        return;
                }
                picks << r;
            };
            for (const auto &[freq, pol] : preferred.value(orbital)) {
                for (const ScanTableEntry &e : all) {
                    if (qAbs(e.tune.freq.value_or(0) - freq) < 1 && e.tune.pol == pol)
                        add(e.tune);
                }
            }
            for (int k = 0; picks.size() < perPosition && k < perPosition * 2; ++k)
                add(all.at(int(all.size()) * (2 * k + 1) / (perPosition * 4)).tune);
            ScanTarget t;
            t.variants = picks;
            t.group = QStringLiteral("src%1").arg(src);
            targets << t;
        }
    }
    return targets;
}

QList<ScanTarget> tableTargets(const QList<ScanTableEntry> &entries)
{
    QList<ScanTarget> targets;
    for (const ScanTableEntry &e : entries) {
        ScanTarget t;
        t.variants << e.tune;
        // The tables still list many DVB-T transmitters that moved to T2.
        if (e.tune.msys == DeliverySystem::DvbT || e.tune.msys == DeliverySystem::DvbT2) {
            TuneRequest other = e.tune;
            other.msys = e.tune.msys == DeliverySystem::DvbT ? DeliverySystem::DvbT2 : DeliverySystem::DvbT;
            if (other.msys == DeliverySystem::DvbT2 && !other.plp)
                other.plp = 0;
            if (other.msys == DeliverySystem::DvbT)
                other.plp.reset();
            t.variants << other;
        }
        targets << t;
    }
    return targets;
}

QList<ScanTarget> terrestrialTargets(const BandPlan &plan, bool dvbt2, bool dvbt)
{
    QList<ScanTarget> targets;
    for (const BandPlan::Channel &c : plan.channels) {
        ScanTarget t;
        TuneRequest r;
        r.freq = c.frequencyMhz;
        r.bw = c.bandwidthMhz;
        if (dvbt2) {
            r.msys = DeliverySystem::DvbT2;
            r.plp = 0;
            t.variants << r;
        }
        if (dvbt) {
            r.msys = DeliverySystem::DvbT;
            r.plp.reset();
            t.variants << r;
        }
        if (!t.variants.isEmpty())
            targets << t;
    }
    return targets;
}

QList<ScanTarget> cableTargets(const BandPlan &plan, const QList<int> &symbolRates, const QList<Modulation> &modulations)
{
    QList<ScanTarget> targets;
    for (const BandPlan::Channel &c : plan.channels) {
        ScanTarget t;
        for (int sr : symbolRates) {
            for (Modulation m : modulations) {
                TuneRequest r;
                r.freq = c.frequencyMhz;
                r.msys = DeliverySystem::DvbC;
                r.sr = sr;
                r.mtype = m;
                t.variants << r;
            }
        }
        targets << t;
    }
    return targets;
}

// ---- Scanner ----

Scanner::Scanner(const Options &options, QObject *parent) : QObject(parent), d(std::make_unique<Private>(this, options))
{
}

Scanner::~Scanner()
{
    d->cancelStream();
}

void Scanner::start(const QList<ScanTarget> &targets)
{
    d->start(targets);
}

void Scanner::cancel()
{
    if (isRunning())
        d->finish(true);
}

bool Scanner::isRunning() const
{
    return d->phase != Private::Phase::Idle || d->stream;
}

ChannelList Scanner::result() const
{
    ChannelList copy = d->list;
    copy.sort();
    return copy;
}

}
