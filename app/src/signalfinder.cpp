// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "signalfinder.h"

using namespace satip;
using namespace Qt::StringLiterals;

namespace {

// Tuners report some level from noise alone.
constexpr int SomeLevel = 45;
// The level moves a little with the dish standing still.
constexpr int BestMargin = 1;
constexpr int CheckMargin = 10;

// The tables, a satellite and its neighbours in the sky differ a little:
// 28.2 and 28.5, 4.8 and 4.9.
bool samePosition(int a, int b)
{
    return qAbs(a - b) <= 10;
}

}

SignalFinder::SignalFinder(Tables tables, QObject *parent) : QObject(parent), m_tables(std::move(tables))
{
    m_reconnect.setSingleShot(true);
    connect(&m_reconnect, &QTimer::timeout, this, &SignalFinder::open);
    m_silence.setSingleShot(true);
    connect(&m_silence, &QTimer::timeout, this, [this] {
        m_answered = false;
        m_level = m_quality = 0;
        onLock(false);
        closeStream();
        open();
        emit changed();
    });
    m_checkExpiry.setSingleShot(true);
    connect(&m_checkExpiry, &QTimer::timeout, this, [this] {
        clearCheck();
        emit changed();
    });
}

SignalFinder::~SignalFinder()
{
    delete m_scanner;
    delete m_stream;
}

void SignalFinder::setServer(const QString &host, quint16 rtspPort)
{
    if (m_running && (host != m_host || rtspPort != m_rtspPort))
        stop();
    m_host = host;
    m_rtspPort = rtspPort;
}

QList<TuneRequest> SignalFinder::transponders(int orbital, int src) const
{
    const ScanTables tables = m_tables();
    QList<TuneRequest> list;
    const auto known = satelliteDetectionTargets(tables, {src}, {orbital});
    if (!known.isEmpty())
        list = known.first().variants;
    QList<TuneRequest> others;
    for (const ScanTableEntry &e : tables.satelliteEntries(orbital, src)) {
        const bool listed = std::any_of(list.cbegin(), list.cend(), [&e](const TuneRequest &t) {
            return t.pol == e.tune.pol && qAbs(t.freq.value_or(0) - e.tune.freq.value_or(0)) < 1;
        });
        if (!listed)
            others << e.tune;
    }
    std::stable_sort(others.begin(), others.end(), [](const TuneRequest &a, const TuneRequest &b) {
        return a.freq.value_or(0) < b.freq.value_or(0);
    });
    return list + others;
}

QString SignalFinder::transponderName(const TuneRequest &tune, int orbital)
{
    const double freq = tune.freq.value_or(0);
    const bool horizontal = tune.pol == Polarization::Horizontal || tune.pol == Polarization::CircularLeft;
    QString name = horizontal ? tr("%1 MHz, horizontal").arg(qRound(freq)) : tr("%1 MHz, vertical").arg(qRound(freq));
    if (orbital == 192 && horizontal) {
        if (qAbs(freq - 11493.75) < 1)
            name += u" (Das Erste HD)"_s;
        else if (qAbs(freq - 11361.75) < 1)
            name += u" (ZDF HD)"_s;
    }
    return name;
}

QString SignalFinder::satelliteName(int orbital) const
{
    const QString position = ScanTables::positionName(orbital);
    for (const SatellitePosition &p : m_tables().satellites()) {
        // "Astra-1M-19.2E"
        if (p.orbital == orbital && !p.files.isEmpty())
            return p.files.first().section(u'-', 0, 0) + u' ' + position;
    }
    return position;
}

bool SignalFinder::start(int src, int orbital, int transponder)
{
    const QList<TuneRequest> list = transponders(orbital, qMax(1, src));
    if (m_host.isEmpty() || transponder < 0 || transponder >= list.size())
        return false;
    stop();
    emit aboutToStart();
    m_orbital = orbital;
    m_tune = list.at(transponder);
    m_tune.pids = PidList::of({si::Pid::Pat, si::Pid::Nit});
    m_running = true;
    open();
    emit changed();
    return true;
}

void SignalFinder::stop()
{
    if (!m_running)
        return;
    m_running = false;
    m_paused = false;
    m_reconnect.stop();
    delete m_scanner;
    clearCheck();
    closeStream();
    m_level = m_quality = 0;
    m_answered = false;
    m_error = {};
    m_locked = false;
    resetBest();
}

void SignalFinder::setPaused(bool paused)
{
    if (!m_running || paused == m_paused)
        return;
    m_paused = paused;
    if (paused) {
        delete m_scanner;
        m_reconnect.stop();
        closeStream();
        m_level = m_quality = 0;
        m_answered = false;
        m_locked = false;
    } else {
        open();
    }
    emit changed();
}

void SignalFinder::resetBest()
{
    m_best = found() ? m_level : 0;
    m_wasFound = found();
    emit changed();
}

void SignalFinder::open()
{
    if (!m_running || m_paused || m_scanner)
        return;
    Stream::Options o;
    o.host = m_host;
    o.rtspPort = m_rtspPort;
    m_stream = new Stream(o, this);
    connect(m_stream, &Stream::signalStatusChanged, this, &SignalFinder::onStatus);
    connect(m_stream, &Stream::readyRead, this, [this] {
        const QByteArray data = m_stream->readAll();
        if (m_locked && m_decoder)
            m_decoder->feed(data);
    });
    connect(m_stream, &Stream::stateChanged, this, [this](Stream::State s) {
        if (s == Stream::State::Playing)
            m_silence.start(silentMs);
        if (s != Stream::State::Failed)
            return;
        m_error = m_stream->lastError();
        m_answered = false;
        m_level = m_quality = 0;
        onLock(false);
        closeStream();
        m_reconnect.start(reconnectMs);
        emit changed();
    });
    m_stream->open(m_tune);
}

void SignalFinder::closeStream()
{
    m_silence.stop();
    m_decoder.reset();
    if (!m_stream)
        return;
    Stream *s = m_stream;
    m_stream = nullptr;
    disconnect(s, nullptr, this, nullptr);
    if (s->state() == Stream::State::Failed || s->state() == Stream::State::Idle) {
        s->deleteLater();
        return;
    }
    // Tear down, then delete; the destructor waits only a moment.
    connect(s, &Stream::stateChanged, s, [s](Stream::State st) {
        if (st == Stream::State::Idle || st == Stream::State::Failed)
            s->deleteLater();
    });
    QTimer::singleShot(3000, s, [s] { s->deleteLater(); });
    s->close();
}

void SignalFinder::onStatus(const SignalStatus &status)
{
    m_silence.start(silentMs);
    m_answered = true;
    m_error = {};
    m_level = qRound(status.levelPercent());
    m_quality = qRound(status.qualityPercent());
    onLock(status.lock);
    if (found()) {
        // What counted before was noise or another satellite.
        m_best = m_wasFound ? qMax(m_best, m_level) : m_level;
        m_wasFound = true;
        clearCheck();
    } else if (!m_wasFound && !m_locked) {
        m_best = qMax(m_best, m_level);
    }
    // The dish has moved since.
    if (m_check && m_check->level && qAbs(*m_check->level - m_level) > CheckMargin)
        clearCheck();
    else if (m_check && !m_check->level)
        m_check->level = m_level;
    emit changed();
}

void SignalFinder::onLock(bool locked)
{
    if (locked == m_locked)
        return;
    m_locked = locked;
    m_received.reset();
    m_transportStream.reset();
    m_decoder.reset();
    if (!locked)
        return;
    // Neighbours can have a transponder on the same frequency: 11493.75 H is
    // on 19.2 and on 28.2 east. The NIT names the position.
    si::Decoder::Callbacks cb;
    cb.pat = [this](const si::Pat &pat) { m_transportStream = pat.transportStreamId; };
    cb.nit = [this](const si::Nit &nit) {
        if (!nit.actual)
            return;
        std::optional<int> position;
        for (const si::TransportStream &ts : nit.transportStreams) {
            const auto *sat = std::get_if<si::SatelliteDelivery>(&ts.delivery);
            if (!sat)
                continue;
            const bool own = ts.transportStreamId == m_transportStream;
            if (own || !position)
                position = sat->orbitalPosition;
            if (own)
                break;
        }
        if (!position || position == m_received)
            return;
        m_received = position;
        if (otherSatellite()) {
            m_wasFound = false;
            m_best = 0;
        }
        emit changed();
    };
    si::Decoder::Options o;
    o.pmt = false;
    o.eit = false;
    o.time = false;
    m_decoder = std::make_unique<si::Decoder>(cb, o);
}

bool SignalFinder::otherSatellite() const
{
    return m_received && !samePosition(*m_received, m_orbital);
}

void SignalFinder::check()
{
    if (!m_running || m_paused || m_scanner)
        return;
    clearCheck();
    QList<int> positions = commonSatellitePositions();
    if (!positions.contains(m_orbital))
        positions << m_orbital;
    std::stable_sort(positions.begin(), positions.end(),
                     [this](int a, int b) { return qAbs(a - m_orbital) < qAbs(b - m_orbital); });
    const auto targets = satelliteDetectionTargets(m_tables(), {input()}, positions, 2);
    if (targets.isEmpty())
        return;
    m_reconnect.stop();
    closeStream();
    m_level = m_quality = 0;
    m_locked = false;
    m_checkProgress = 0;

    Scanner::Options o;
    o.host = m_host;
    o.rtspPort = m_rtspPort;
    o.followNit = false;
    o.lockTimeoutMs = checkLockMs;
    m_scanner = new Scanner(o, this);
    connect(m_scanner, &Scanner::progress, this, [this](int done, int total) {
        m_checkProgress = total > 0 ? double(done) / total : 0;
        emit changed();
    });
    connect(m_scanner, &Scanner::signalStatusChanged, this, [this](const SignalStatus &s) {
        m_level = qRound(s.levelPercent());
        m_quality = qRound(s.qualityPercent());
        emit changed();
    });
    connect(m_scanner, &Scanner::failed, this, [this](const Error &e) { m_error = e; });
    connect(m_scanner, &Scanner::finished, this, &SignalFinder::onCheckFinished);
    m_scanner->start(targets);
    emit changed();
}

void SignalFinder::onCheckFinished(bool cancelled)
{
    if (!m_scanner)
        return;
    const QList<ScanTransponder> list = m_scanner->result().transponders;
    m_scanner->deleteLater();
    m_scanner = nullptr;
    m_level = m_quality = 0;
    if (!cancelled && !m_error.isError()) {
        m_check = CheckResult{!list.isEmpty(), list.isEmpty() ? std::nullopt : list.first().orbitalPosition, {}};
        m_checkExpiry.start(checkResultMs);
    }
    open();
    emit changed();
}

void SignalFinder::clearCheck()
{
    m_check.reset();
    m_checkExpiry.stop();
}

SignalFinder::Phase SignalFinder::phase() const
{
    if (!m_running)
        return Phase::Idle;
    if (m_scanner)
        return Phase::Checking;
    if (m_locked)
        return found() ? Phase::Found : Phase::Other;
    if (m_check)
        return Phase::Checked;
    if (!m_answered)
        return Phase::Waiting;
    if (m_wasFound)
        return Phase::Past;
    return m_level >= SomeLevel ? Phase::Signal : Phase::Nothing;
}

QString SignalFinder::title() const
{
    switch (phase()) {
    case Phase::Idle:
        break;
    case Phase::Waiting:
        return m_error.isError() ? tr("No connection") : tr("Connecting…");
    case Phase::Nothing:
        return tr("No satellite here");
    case Phase::Signal:
        return tr("There is a signal");
    case Phase::Found:
        return tr("%1 found").arg(satellite());
    case Phase::Past:
        return tr("Turned too far");
    case Phase::Checking:
        return tr("Checking…");
    case Phase::Checked:
        if (!m_check->signal)
            return tr("No known satellite here");
        return m_check->orbital ? tr("This is %1").arg(satelliteName(*m_check->orbital)) : tr("Unknown satellite");
    case Phase::Other:
        return tr("This is %1").arg(satelliteName(*m_received));
    }
    return {};
}

QString SignalFinder::text() const
{
    const auto way = [this](int here) {
        const QString wanted = ScanTables::positionName(m_orbital);
        return m_orbital > here ? tr("%1 is further east.").arg(wanted) : tr("%1 is further west.").arg(wanted);
    };
    switch (phase()) {
    case Phase::Idle:
        break;
    case Phase::Waiting:
        if (m_error.kind == Error::Kind::ServiceUnavailable)
            return tr("All tuners of the server are in use. Trying again…");
        return m_error.isError() ? tr("The server does not answer. Check the Wi-Fi here. Trying again…") : QString();
    case Phase::Nothing:
        return tr("Turn the dish slowly and wait a moment after each step.");
    case Phase::Signal:
        return tr("Keep turning slowly. If it stays like this, it may be another satellite.");
    case Phase::Found:
        return m_level + BestMargin >= m_best ? tr("This is the best point so far. Tighten the screws and check that it stays.")
                                              : tr("It was better before: %1 %. Turn back a little.").arg(m_best);
    case Phase::Past:
        return tr("Turn back a little. The best was %1 %.").arg(m_best);
    case Phase::Checking:
        return tr("Hold the dish still. This can take a minute.");
    case Phase::Checked:
        if (!m_check->signal)
            return tr("Turn the dish slowly and wait a moment after each step.");
        if (!m_check->orbital)
            return tr("It does not say which one it is. Keep turning slowly.");
        return samePosition(*m_check->orbital, m_orbital)
            ? tr("The right satellite, but nothing on this transponder. Choose another one.")
            : way(*m_check->orbital);
    case Phase::Other:
        return way(*m_received);
    }
    return {};
}
