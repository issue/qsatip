// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "scancontroller.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#if QT_CONFIG(process)
#include <QProcess>
#endif
#include <QSettings>
#include <QStandardPaths>

#include <functional>

using namespace satip;
using namespace Qt::StringLiterals;

ScanController::ScanController(QObject *parent) : QObject(parent), m_tables(tableRoots()) {}

QStringList ScanController::tableRoots()
{
    // A downloaded update first, then the copy inside the app.
    return {QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/dtv-scan-tables"_s,
            u":/dtv-scan-tables"_s};
}

QString ScanController::tablesInfo() const
{
    if (!m_tablesMessage.isEmpty())
        return m_tablesMessage;
    const QString updated = tableRoots().first();
    if (QFile::exists(updated + u"/SOURCE"_s)) {
        const QDateTime when = QFileInfo(updated + u"/SOURCE"_s).lastModified();
        return tr("Updated on %1").arg(QLocale().toString(when.date(), QLocale::ShortFormat));
    }
    QFile f(u":/dtv-scan-tables/SOURCE"_s);
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (line.startsWith("Last-Modified:")) {
                const QString text = QString::fromLatin1(line.mid(14).trimmed());
                // Qt reads only numeric time zones.
                const QDateTime when = QDateTime::fromString(QString(text).replace(u"GMT"_s, u"+0000"_s), Qt::RFC2822Date);
                return tr("From the app, as of %1")
                    .arg(when.isValid() ? QLocale().toString(when.date(), QLocale::ShortFormat) : text);
            }
        }
    }
    return {};
}

void ScanController::updateTables()
{
#if QT_CONFIG(process)
    if (m_updatingTables)
        return;
    m_updatingTables = true;
    m_tablesMessage = tr("Downloading…");
    emit tablesChanged();

    m_tablesDir = std::make_unique<QTemporaryDir>();
    auto fail = [this](const QString &why) {
        m_tablesDir.reset();
        m_updatingTables = false;
        m_tablesMessage = tr("Update failed: %1").arg(why);
        emit tablesChanged();
    };
    // curl and tar come with macOS, Linux and Windows 10 and later. curl also
    // speaks TLS 1.3, which linuxtv.org needs and Secure Transport lacks.
    auto run = [this](const QString &program, const QStringList &args, std::function<void(QString)> next) {
        auto *p = new QProcess(this);
        p->setWorkingDirectory(m_tablesDir->path());
        connect(p, &QProcess::finished, this, [p, next](int code, QProcess::ExitStatus status) {
            p->deleteLater();
            const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
            next(status == QProcess::NormalExit && code == 0 ? QString() : (err.isEmpty() ? QStringLiteral("exit %1").arg(code) : err));
        });
        connect(p, &QProcess::errorOccurred, this, [p, next, program](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                p->deleteLater();
                next(QStringLiteral("%1 not found").arg(program));
            }
        });
        p->start(program, args);
    };
    run(u"curl"_s, {u"-fsSL"_s, u"--max-time"_s, u"120"_s, u"-o"_s, u"tables.tar.bz2"_s,
                    u"https://linuxtv.org/downloads/dtv-scan-tables/dtv-scan-tables-LATEST.tar.bz2"_s},
        [this, fail, run](const QString &error) {
            if (!error.isEmpty())
                return fail(error);
            m_tablesMessage = tr("Unpacking…");
            emit tablesChanged();
            run(u"tar"_s, {u"-xjf"_s, u"tables.tar.bz2"_s}, [this, fail](const QString &error) {
                const QString base = m_tablesDir->filePath(u"usr/share/dvb"_s);
                if (!error.isEmpty() || !QDir(base + u"/dvb-s"_s).exists())
                    return fail(error.isEmpty() ? tr("unexpected contents") : error);
                const QString target = tableRoots().first();
                QDir(target).removeRecursively();
                QDir().mkpath(target);
                bool ok = true;
                for (const QString &name : {u"dvb-s"_s, u"dvb-t"_s, u"dvb-c"_s, u"COPYING"_s, u"COPYING.LGPL"_s})
                    ok = QFile::rename(base + u'/' + name, target + u'/' + name) && ok;
                if (!ok) {
                    QDir(target).removeRecursively();
                    return fail(tr("could not move the files"));
                }
                QFile source(target + u"/SOURCE"_s);
                if (source.open(QIODevice::WriteOnly))
                    source.write("Downloaded from https://linuxtv.org/downloads/dtv-scan-tables/\n");
                m_tablesDir.reset();
                m_tables = ScanTables(tableRoots());
                m_updatingTables = false;
                m_tablesMessage.clear();
                emit tablesChanged();
            });
        });
#endif
}

QVariantList ScanController::antenna() const
{
    QSettings settings;
    QVariantList list;
    const int count = qBound(1, settings.value(u"antenna/inputs"_s, 4).toInt(), 255);
    for (int src = 1; src <= count; ++src) {
        const QVariant v = settings.value(u"antenna/src%1"_s.arg(src));
        list << (v.isValid() ? QVariant(v.toInt()) : QVariant());
    }
    return list;
}

void ScanController::setAntenna(int src, const QVariant &orbital)
{
    if (src < 1 || src > 255)
        return;
    QSettings settings;
    if (src > settings.value(u"antenna/inputs"_s, 4).toInt())
        settings.setValue(u"antenna/inputs"_s, src);
    const QString key = u"antenna/src%1"_s.arg(src);
    if (orbital.isNull() || !orbital.isValid())
        settings.remove(key);
    else
        settings.setValue(key, orbital.toInt());
    emit antennaChanged();
}

void ScanController::setInputCount(int count)
{
    count = qBound(1, count, 255);
    QSettings settings;
    const int old = settings.value(u"antenna/inputs"_s, 4).toInt();
    for (int src = count + 1; src <= old; ++src)
        settings.remove(u"antenna/src%1"_s.arg(src));
    settings.setValue(u"antenna/inputs"_s, count);
    emit antennaChanged();
}

QString ScanController::positionName(int orbital)
{
    return ScanTables::positionName(orbital);
}

QVariantList ScanController::satellitePositions() const
{
    QVariantList list;
    // The common positions first, in their order, then the rest east to west.
    QList<SatellitePosition> positions = m_tables.satellites();
    const QList<int> common = commonSatellitePositions();
    std::stable_sort(positions.begin(), positions.end(), [&common](const SatellitePosition &a, const SatellitePosition &b) {
        const qsizetype ia = common.indexOf(a.orbital), ib = common.indexOf(b.orbital);
        return (ia < 0 ? common.size() : ia) < (ib < 0 ? common.size() : ib);
    });
    for (const SatellitePosition &p : std::as_const(positions)) {
        QStringList names;
        for (const QString &f : p.files)
            names << f.section(u'-', 0, -2);
        names.removeDuplicates();
        list << QVariantMap{{u"orbital"_s, p.orbital}, {u"name"_s, ScanTables::positionName(p.orbital)},
                            {u"satellites"_s, names.join(u", "_s)}};
    }
    return list;
}

namespace {

QString folderOf(const QString &system)
{
    return system == u"dvbc" ? u"dvb-c"_s : u"dvb-t"_s;
}

QString countryName(const QString &code)
{
    const QLocale::Territory t = QLocale::codeToTerritory(code.toUpper());
    return t == QLocale::AnyTerritory ? code.toUpper() : QLocale::territoryToString(t);
}

}

QVariantList ScanController::countries(const QString &system) const
{
    QStringList codes;
    for (const QString &file : m_tables.regions(folderOf(system))) {
        const QString code = file.section(u'-', 0, 0);
        if (code.size() == 2 && !codes.contains(code))
            codes << code;
    }
    QVariantList list;
    for (const QString &c : codes)
        list << QVariantMap{{u"code"_s, c}, {u"name"_s, countryName(c)}};
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(u"name"_s).toString().localeAwareCompare(b.toMap().value(u"name"_s).toString()) < 0;
    });
    return list;
}

QVariantList ScanController::regions(const QString &system, const QString &country) const
{
    QVariantList list;
    for (const QString &file : m_tables.regions(folderOf(system))) {
        if (file.section(u'-', 0, 0) != country)
            continue;
        QString name = file.section(u'-', 1);
        name.replace(u'_', u' ');
        if (name == u"All")
            name = tr("Whole country");
        list << QVariantMap{{u"file"_s, file}, {u"name"_s, name}};
    }
    return list;
}

QString ScanController::defaultCountry(const QString &system) const
{
    const QString code = QLocale::territoryToCode(QLocale::system().territory()).toLower();
    for (const QVariant &c : countries(system)) {
        if (c.toMap().value(u"code"_s) == code)
            return code;
    }
    return {};
}

ScanController::~ScanController()
{
    delete m_scanner;
#if QT_CONFIG(process)
    // An update still running: Windows can't remove its folder before it ends.
    const auto processes = findChildren<QProcess *>();
    for (QProcess *p : processes) {
        p->disconnect(this);
        p->kill();
        p->waitForFinished(1000);
    }
#endif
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
    m_level = m_quality = 0;
    m_locked = false;
    emit foundChanged();
    emit progressChanged();
}

bool ScanController::start(const QString &system, const QVariantMap &options)
{
    if (running() || m_host.isEmpty())
        return false;

    QList<ScanTarget> targets;
    const QString region = options.value(u"region"_s).toString();
    if ((system == u"dvbt" || system == u"dvbc") && !region.isEmpty()) {
        targets = tableTargets(m_tables.entries(folderOf(system), region));
        if (targets.isEmpty()) {
            emit errorOccurred(tr("No tuning data for %1.").arg(region));
            return false;
        }
    } else if (system == u"dvbt") {
        const bool vhf = options.value(QStringLiteral("vhf")).toBool();
        targets = terrestrialTargets(BandPlan::europe(vhf), options.value(QStringLiteral("t2"), true).toBool(),
                                     options.value(QStringLiteral("t"), true).toBool());
    } else if (system == u"dvbs" && options.value(u"frequency"_s).toDouble() <= 0) {
        const int src = qMax(1, options.value(u"src"_s, 1).toInt());
        const QVariant orbital = antenna().value(src - 1);
        if (orbital.isNull()) {
            emit errorOccurred(tr("Set the satellite of input %1 first, or give a transponder.").arg(src));
            return false;
        }
        targets = tableTargets(m_tables.satelliteEntries(orbital.toInt(), src));
        if (targets.isEmpty()) {
            emit errorOccurred(tr("No tuning data for %1.").arg(ScanTables::positionName(orbital.toInt())));
            return false;
        }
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
    m_detecting = false;

    Scanner::Options so;
    so.host = m_host;
    so.rtspPort = m_rtspPort;
    delete m_scanner;
    m_scanner = new Scanner(so, this);
    connectScanner();
    m_scanner->start(targets);
    emit stateChanged();
    return true;
}

bool ScanController::detectSatellites(const QVariantList &inputs)
{
    if (running() || m_host.isEmpty())
        return false;
    QList<int> sources;
    for (const QVariant &v : inputs)
        sources << v.toInt();
    const QList<ScanTarget> targets = satelliteDetectionTargets(m_tables, sources, commonSatellitePositions());
    if (targets.isEmpty())
        return false;
    emit aboutToStart();
    clearFound();
    m_hasResult = false;
    m_result = {};
    m_detecting = true;

    Scanner::Options so;
    so.host = m_host;
    so.rtspPort = m_rtspPort;
    so.followNit = false;
    delete m_scanner;
    m_scanner = new Scanner(so, this);
    connectScanner();
    connect(m_scanner, &Scanner::tuning, this, [this](const TuneRequest &r) {
        m_status = tr("Input %1: trying %2 MHz").arg(r.src.value_or(1)).arg(r.freq.value_or(0));
        emit progressChanged();
    });
    m_scanner->start(targets);
    emit stateChanged();
    return true;
}

void ScanController::connectScanner()
{
    connect(m_scanner, &Scanner::tuning, this, [this](const TuneRequest &r) {
        m_status = tr("Searching %1 MHz").arg(r.freq.value_or(0));
        m_level = m_quality = 0;
        m_locked = false;
        emit progressChanged();
    });
    connect(m_scanner, &Scanner::progress, this, [this](int done, int total) {
        m_progress = total > 0 ? double(done) / total : 0;
        emit progressChanged();
    });
    connect(m_scanner, &Scanner::signalStatusChanged, this, [this](const SignalStatus &s) {
        m_level = qRound(s.levelPercent());
        m_quality = qRound(s.qualityPercent());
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
        if (m_detecting) {
            QVariantMap found;
            for (const ScanTransponder &t : m_scanner->result().transponders) {
                if (t.orbitalPosition)
                    found.insert(QString::number(t.tune.src.value_or(1)), *t.orbitalPosition);
            }
            m_progress = 1;
            m_status = found.isEmpty() ? (cancelled ? tr("Stopped") : tr("No satellite found on these inputs."))
                                       : tr("Found %n satellite(s).", nullptr, int(found.size()));
            emit progressChanged();
            emit stateChanged();
            emit detectionFinished(found);
            return;
        }
        m_result = m_scanner->result();
        m_hasResult = !m_result.services.isEmpty();
        m_progress = 1;
        m_status = m_hasResult ? (cancelled ? tr("Stopped") : tr("Done"))
                               : (cancelled ? tr("Stopped, nothing found yet.") : tr("Nothing found."));
        emit progressChanged();
        emit stateChanged();
    });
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
