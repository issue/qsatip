// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "epgupdater.h"

#include "epgstore.h"

#include <QLoggingCategory>

#include <algorithm>

Q_DECLARE_LOGGING_CATEGORY(lcEpg)

using namespace satip;

EpgUpdater::EpgUpdater(EpgStore *epg, QObject *parent) : QObject(parent), m_epg(epg)
{
    m_timer.setInterval(500);
    connect(&m_timer, &QTimer::timeout, this, &EpgUpdater::tick);
}

EpgUpdater::~EpgUpdater()
{
    m_running = false;
    delete m_stream;
}

void EpgUpdater::start(const QList<Target> &targets)
{
    if (m_running || targets.isEmpty())
        return;
    m_targets = targets;
    m_index = -1;
    m_events = 0;
    m_running = true;
    emit runningChanged();
    next();
}

void EpgUpdater::cancel()
{
    if (!m_running)
        return;
    m_running = false;
    m_timer.stop();
    closeStream();
    m_status.clear();
    emit runningChanged();
    emit progressChanged();
    emit finished(m_events);
}

// Counts the time on the current transponder too: iOS stops background work
// that doesn't get on.
double EpgUpdater::progress() const
{
    if (m_targets.isEmpty())
        return 0;
    double part = 0;
    if (m_running && m_since.isValid())
        part = std::min(0.95, double(m_since.elapsed()) / MaxDwellMs);
    return std::clamp((m_index + part) / m_targets.size(), 0.0, 1.0);
}

void EpgUpdater::next()
{
    m_timer.stop();
    m_since.invalidate();
    ++m_index;
    if (m_index >= m_targets.size()) {
        closeStream();
        m_running = false;
        m_status.clear();
        qCInfo(lcEpg) << "guide update done," << m_events << "events";
        emit runningChanged();
        emit progressChanged();
        emit finished(m_events);
        return;
    }
    m_status = tr("Programme guide: %1 (%2 of %3)").arg(m_targets[m_index].label).arg(m_index + 1).arg(m_targets.size());
    emit progressChanged();

    // One tuner may be all there is: the old session goes first.
    Stream *previous = m_stream;
    closeStream();
    if (previous)
        connect(previous, &QObject::destroyed, this, [this, index = m_index] {
            if (m_running && m_index == index)
                openCurrent();
        });
    else
        openCurrent();
}

void EpgUpdater::openCurrent()
{
    const Target &t = m_targets[m_index];
    si::Decoder::Callbacks cb;
    cb.eit = [this](const si::Eit &eit) {
        m_epg->add(eit);
        m_events += int(eit.events.size());
        m_sinceNew.start();
    };
    m_pat.reset();
    m_sdt.reset();
    auto tables = [this] {
        if (m_pat && m_sdt)
            emit tablesSeen(m_targets[m_index].tune.toQuery(), *m_pat, *m_sdt);
    };
    cb.pat = [this, tables](const si::Pat &pat) {
        if (m_pat)
            return;
        m_pat = pat;
        tables();
    };
    cb.sdt = [this, tables](const si::Sdt &sdt) {
        if (m_sdt || !sdt.actual)
            return;
        m_sdt = sdt;
        tables();
    };
    si::Decoder::Options o;
    o.pmt = false;
    o.nit = false;
    o.time = false;
    o.eitSchedule = true;
    o.eitOther = true;
    m_decoder = std::make_unique<si::Decoder>(cb, o);

    m_stream = new Stream(t.options, this);
    m_stream->buffer()->setTapPids({si::Pid::Pat, si::Pid::Sdt, si::Pid::Eit});
    connect(m_stream, &Stream::stateChanged, this, [this](Stream::State s) {
        if (s == Stream::State::Failed && m_running) {
            qCInfo(lcEpg) << "guide update: skipping" << m_targets[m_index].label << m_stream->lastError().message;
            next();
        }
    });
    TuneRequest tune = t.tune;
    tune.pids = PidList::of({si::Pid::Pat, si::Pid::Sdt, si::Pid::Eit});
    m_stream->open(tune);
    m_gotData = false;
    m_since.start();
    m_sinceNew.start();
    m_timer.start();
}

void EpgUpdater::tick()
{
    if (!m_stream)
        return;
    // Nobody reads the main buffer here.
    m_stream->buffer()->clear();
    const QByteArray data = m_stream->buffer()->takeTapped();
    if (!data.isEmpty()) {
        m_gotData = true;
        m_decoder->feed(data);
    }
    const qint64 elapsed = m_since.elapsed();
    const bool noData = !m_gotData && elapsed > NoDataMs;
    const bool quiet = m_gotData && elapsed > 10000 && m_sinceNew.elapsed() > QuietMs;
    if (noData || quiet || elapsed > MaxDwellMs)
        next();
}

void EpgUpdater::closeStream()
{
    if (!m_stream)
        return;
    Stream *s = m_stream;
    m_stream = nullptr;
    s->disconnect(this);
    if (s->state() == Stream::State::Idle || s->state() == Stream::State::Failed) {
        s->deleteLater();
        return;
    }
    connect(s, &Stream::stateChanged, s, [s](Stream::State st) {
        if (st == Stream::State::Idle || st == Stream::State::Failed)
            s->deleteLater();
    });
    QTimer::singleShot(3000, s, &QObject::deleteLater);
    s->close();
}
