// SPDX-License-Identifier: GPL-3.0-or-later
#include "scancontroller.h"

using namespace satip;

ScanController::ScanController(QObject *parent) : QObject(parent) {}

ScanController::~ScanController()
{
    delete m_scanner;
}

void ScanController::setServer(const QString &host, quint16 rtspPort, const QStringList &systems)
{
    if (running() && host != m_host)
        cancel();
    m_host = host;
    m_rtspPort = rtspPort;
    if (systems != m_systems) {
        m_systems = systems;
        emit systemsChanged();
    }
}

void ScanController::clearFound()
{
    m_tv = m_radio = m_transponders = 0;
    m_found.clear();
    m_progress = 0;
    m_level = 0;
    m_locked = false;
    emit foundChanged();
    emit progressChanged();
}

bool ScanController::start(const QString &system, const QVariantMap &options)
{
    if (running() || m_host.isEmpty())
        return false;

    QList<ScanTarget> targets;
    if (system == u"dvbt") {
        const bool vhf = options.value(QStringLiteral("vhf")).toBool();
        targets = terrestrialTargets(BandPlan::europe(vhf), options.value(QStringLiteral("t2"), true).toBool(),
                                     options.value(QStringLiteral("t"), true).toBool());
    } else if (system == u"dvbc") {
        const double freq = options.value(QStringLiteral("frequency")).toDouble();
        const int sr = options.value(QStringLiteral("symbolRate")).toInt();
        const auto mod = parseModulation(options.value(QStringLiteral("modulation")).toString());
        const QList<int> rates = sr > 0 ? QList<int>{sr} : QList<int>{6900, 6875, 6111};
        const QList<Modulation> mods = mod ? QList<Modulation>{*mod} : QList<Modulation>{Modulation::Qam256, Modulation::Qam64};
        targets = cableTargets(freq > 0 ? BandPlan::range(freq, freq, 8, 8) : BandPlan::range(114, 858, 8, 8), rates, mods);
    } else if (system == u"dvbs") {
        const double freq = options.value(QStringLiteral("frequency")).toDouble();
        const int sr = options.value(QStringLiteral("symbolRate")).toInt();
        const auto pol = parsePolarization(options.value(QStringLiteral("polarization")).toString());
        if (freq <= 0 || sr <= 0 || !pol) {
            emit errorOccurred(tr("A satellite scan needs a frequency, polarization and symbol rate."));
            return false;
        }
        TuneRequest r;
        r.src = qMax(1, options.value(QStringLiteral("src"), 1).toInt());
        r.freq = freq;
        r.pol = *pol;
        r.sr = sr;
        r.msys = DeliverySystem::DvbS2;
        r.mtype = Modulation::Psk8;
        r.ro = RollOff::R035;
        r.plts = false;
        ScanTarget t;
        t.variants << r;
        TuneRequest qpsk = r;
        qpsk.mtype = Modulation::Qpsk;
        t.variants << qpsk;
        TuneRequest s1 = r;
        s1.msys = DeliverySystem::DvbS;
        s1.mtype.reset();
        s1.ro.reset();
        s1.plts.reset();
        t.variants << s1;
        targets << t;
    } else {
        return false;
    }

    emit aboutToStart();
    clearFound();
    m_hasResult = false;
    m_result = {};

    Scanner::Options so;
    so.host = m_host;
    so.rtspPort = m_rtspPort;
    delete m_scanner;
    m_scanner = new Scanner(so, this);
    connect(m_scanner, &Scanner::tuning, this, [this](const TuneRequest &r) {
        m_status = tr("Searching %1 MHz").arg(r.freq.value_or(0));
        m_locked = false;
        emit progressChanged();
    });
    connect(m_scanner, &Scanner::progress, this, [this](int done, int total) {
        m_progress = total > 0 ? double(done) / total : 0;
        emit progressChanged();
    });
    connect(m_scanner, &Scanner::signalStatusChanged, this, [this](const SignalStatus &s) {
        m_level = qRound(s.levelPercent());
        m_locked = s.lock;
        emit progressChanged();
    });
    connect(m_scanner, &Scanner::transponderFound, this, [this](const ScanTransponder &) {
        ++m_transponders;
        emit foundChanged();
    });
    connect(m_scanner, &Scanner::serviceFound, this, [this](const ScanService &s) {
        if (s.kind == ScanService::Kind::Tv)
            ++m_tv;
        else if (s.kind == ScanService::Kind::Radio)
            ++m_radio;
        else
            return;
        m_found.prepend(s.scrambled ? tr("%1 (scrambled)").arg(s.name) : s.name);
        emit foundChanged();
    });
    connect(m_scanner, &Scanner::failed, this, [this](const Error &e) {
        emit errorOccurred(tr("Scan failed: %1").arg(e.message));
    });
    connect(m_scanner, &Scanner::finished, this, [this](bool cancelled) {
        m_result = m_scanner->result();
        m_hasResult = !m_result.services.isEmpty();
        m_progress = 1;
        m_status = m_hasResult ? (cancelled ? tr("Stopped") : tr("Done"))
                               : (cancelled ? tr("Stopped, nothing found yet.") : tr("Nothing found."));
        emit progressChanged();
        emit stateChanged();
    });
    m_scanner->start(targets);
    emit stateChanged();
    return true;
}

void ScanController::cancel()
{
    if (m_scanner)
        m_scanner->cancel();
}

void ScanController::save()
{
    if (!m_hasResult)
        return;
    emit saveRequested(m_result);
    discard();
}

void ScanController::discard()
{
    m_hasResult = false;
    m_result = {};
    clearFound();
    m_status.clear();
    emit stateChanged();
}
