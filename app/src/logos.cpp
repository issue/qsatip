// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "logos.h"

#include "channelstore.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>

Q_LOGGING_CATEGORY(lcLogos, "qsatip.logos")

using namespace Qt::StringLiterals;

namespace {

const QString Repository = u"tv-logo/tv-logos"_s;

// Collection codes that stand for a region rather than a country.
const QSet<QString> RegionCodes{u"int"_s, u"eu"_s, u"afr"_s, u"asi"_s, u"lam"_s, u"mea"_s, u"car"_s};

QString collectionCode(QString iso)
{
    iso = iso.toLower();
    return iso == u"gb" ? u"uk"_s : iso;
}

}

QString LogoIndex::compact(const QString &name)
{
    QString s = name.toLower();
    s.replace(QRegularExpression(u"\\([^)]*\\)\\s*$"_s), QString());
    s.replace(u'ß', u"ss"_s);
    s.replace(u'+', u" plus "_s);
    s.replace(u'&', u" and "_s);
    // Accents off: decompose and keep the base letters.
    const QString decomposed = s.normalized(QString::NormalizationForm_KD);
    QString plain;
    for (const QChar c : decomposed) {
        if (c.category() != QChar::Mark_NonSpacing)
            plain += c;
    }
    QStringList words = plain.split(QRegularExpression(u"[^a-z0-9]+"_s), Qt::SkipEmptyParts);
    static const QSet<QString> drop{u"hd"_s, u"sd"_s, u"uhd"_s, u"fhd"_s, u"4k"_s, u"tv"_s};
    // At the end, as long as a real name is left ("n-tv" stays).
    while (words.size() > 1 && drop.contains(words.last())
           && QStringView(words.join(QString())).chopped(words.last().size()).size() >= 3)
        words.removeLast();
    words.removeIf([](const QString &w) { return w == u"hd" || w == u"uhd" || w == u"fhd"; });
    QString result = words.join(QString());
    // Short forms the collection writes out.
    if (result.startsWith(u"pro7"))
        result.replace(0, 4, u"prosieben"_s);
    return result;
}

QString LogoIndex::bracketLanguage(const QString &name)
{
    static const QRegularExpression re(u"\\(([a-z]{3})\\)\\s*$"_s, QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(name);
    return m.hasMatch() ? m.captured(1).toLower() : QString();
}

QStringList LogoIndex::countriesOfLanguage(const QString &language)
{
    static const QHash<QString, QStringList> map{
        {u"deu"_s, {u"de"_s, u"at"_s, u"ch"_s}}, {u"ger"_s, {u"de"_s, u"at"_s, u"ch"_s}},
        {u"eng"_s, {u"uk"_s, u"us"_s, u"ie"_s, u"int"_s}},
        {u"fra"_s, {u"fr"_s, u"be"_s, u"ch"_s, u"lu"_s}}, {u"fre"_s, {u"fr"_s, u"be"_s, u"ch"_s, u"lu"_s}},
        {u"ita"_s, {u"it"_s, u"ch"_s}}, {u"spa"_s, {u"es"_s, u"mx"_s, u"ar"_s}}, {u"por"_s, {u"pt"_s, u"br"_s}},
        {u"nld"_s, {u"nl"_s, u"be"_s}}, {u"dut"_s, {u"nl"_s, u"be"_s}}, {u"pol"_s, {u"pl"_s}},
        {u"ces"_s, {u"cz"_s}}, {u"cze"_s, {u"cz"_s}}, {u"slk"_s, {u"sk"_s}}, {u"slo"_s, {u"sk"_s}},
        {u"hun"_s, {u"hu"_s}}, {u"ron"_s, {u"ro"_s}}, {u"rum"_s, {u"ro"_s}}, {u"bul"_s, {u"bg"_s}},
        {u"hrv"_s, {u"hr"_s}}, {u"srp"_s, {u"rs"_s}}, {u"slv"_s, {u"si"_s}}, {u"ell"_s, {u"gr"_s}},
        {u"gre"_s, {u"gr"_s}}, {u"tur"_s, {u"tr"_s}}, {u"rus"_s, {u"ru"_s}}, {u"ukr"_s, {u"ua"_s}},
        {u"lit"_s, {u"lt"_s}}, {u"sqi"_s, {u"al"_s}}, {u"alb"_s, {u"al"_s}}, {u"heb"_s, {u"il"_s}},
        {u"ara"_s, {u"ae"_s, u"lb"_s, u"mea"_s}}, {u"dan"_s, {u"dk"_s}}, {u"swe"_s, {u"se"_s}},
        {u"nor"_s, {u"no"_s}}, {u"fin"_s, {u"fi"_s}}, {u"isl"_s, {u"is"_s}}, {u"ice"_s, {u"is"_s}},
        {u"mlt"_s, {u"mt"_s}}, {u"hin"_s, {u"in"_s}}, {u"ltz"_s, {u"lu"_s}}};
    return map.value(language.toLower());
}

QString LogoIndex::countryOfNetwork(quint16 onid)
{
    if (onid < 0x2000 || onid > 0x21ff)
        return {};
    static const QHash<int, QString> iso{
        {8, u"al"_s},   {32, u"ar"_s},  {36, u"au"_s},  {40, u"at"_s},  {56, u"be"_s},  {76, u"br"_s},
        {100, u"bg"_s}, {124, u"ca"_s}, {152, u"cl"_s}, {188, u"cr"_s}, {191, u"hr"_s}, {203, u"cz"_s},
        {208, u"dk"_s}, {246, u"fi"_s}, {250, u"fr"_s}, {276, u"de"_s}, {300, u"gr"_s}, {344, u"hk"_s},
        {348, u"hu"_s}, {352, u"is"_s}, {356, u"in"_s}, {360, u"id"_s}, {372, u"ie"_s}, {376, u"il"_s},
        {380, u"it"_s}, {422, u"lb"_s}, {440, u"lt"_s}, {442, u"lu"_s}, {458, u"my"_s}, {470, u"mt"_s},
        {484, u"mx"_s}, {528, u"nl"_s}, {554, u"nz"_s}, {578, u"no"_s}, {608, u"ph"_s}, {616, u"pl"_s},
        {620, u"pt"_s}, {642, u"ro"_s}, {643, u"ru"_s}, {688, u"rs"_s}, {702, u"sg"_s}, {703, u"sk"_s},
        {705, u"si"_s}, {710, u"za"_s}, {724, u"es"_s}, {752, u"se"_s}, {756, u"ch"_s}, {784, u"ae"_s},
        {792, u"tr"_s}, {804, u"ua"_s}, {826, u"uk"_s}, {840, u"us"_s}};
    return iso.value(onid - 0x2000);
}

LogoIndex::Hints LogoIndex::hintsFor(const Channel &channel, const QString &localCountry, const QString &listCountry)
{
    Hints h;
    // The list says more than the device's settings.
    h.localCountry = listCountry.isEmpty() ? collectionCode(localCountry) : listCountry;
    auto add = [&](const QString &country, int weight) {
        if (!country.isEmpty())
            h.countries[country] = std::max(h.countries.value(country), weight);
    };
    quint16 onid = 0;
    if (channel.service)
        onid = channel.service->originalNetworkId;
    else if (!channel.serviceRef.isEmpty())
        onid = quint16(channel.serviceRef.section(u'.', 0, 0).toUInt());
    add(countryOfNetwork(onid), 100);

    QStringList languages;
    const QString bracket = bracketLanguage(channel.originalName);
    if (!bracket.isEmpty())
        languages << bracket;
    if (channel.service) {
        for (const auto &a : channel.service->audio) {
            if (!a.language.isEmpty() && !a.audioDescription && !languages.contains(a.language.toLower()))
                languages << a.language.toLower();
        }
    }
    for (int i = 0; i < languages.size(); ++i) {
        for (const QString &c : countriesOfLanguage(languages[i]))
            add(c, i == 0 ? 40 : 20);
    }
    return h;
}

void LogoIndex::setPaths(const QStringList &paths)
{
    m_paths.clear();
    m_byKey.clear();
    for (const QString &path : paths) {
        if (!path.startsWith(u"countries/") || !path.endsWith(u".png") || path.contains(u"/obsolete"))
            continue;
        QString file = path.section(u'/', -1);
        file.chop(4);
        QStringList tokens = file.split(u'-', Qt::SkipEmptyParts);
        if (tokens.size() < 2)
            continue;
        Entry e;
        e.path = path;
        e.country = tokens.takeLast();
        if (e.country == u"obsolete")
            continue;
        e.hd = path.contains(u"/hd/");
        while (tokens.size() > 1 && (tokens.last() == u"alt" || tokens.last() == u"hd" || tokens.last() == u"uhd")) {
            if (tokens.last() == u"alt")
                e.alt = true;
            else
                e.hd = true;
            tokens.removeLast();
        }
        const QString key = compact(tokens.join(u' '));
        if (key.isEmpty())
            continue;
        m_paths << path;
        m_byKey[key] << e;
    }
}

QList<LogoIndex::Candidate> LogoIndex::rank(const QList<Entry> &entries, const Hints &hints) const
{
    QList<std::pair<Candidate, const Entry *>> list;
    for (const Entry &e : entries) {
        int score = hints.countries.value(e.country);
        if (e.country == hints.localCountry)
            score += 15;
        if (RegionCodes.contains(e.country))
            score += 5;
        list.push_back({Candidate{e.path, e.country, score}, &e});
    }
    std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) {
        if (a.first.score != b.first.score)
            return a.first.score > b.first.score;
        // The plain logo before alternatives and HD versions.
        const int wa = (a.second->alt ? 2 : 0) + (a.second->hd ? 1 : 0);
        const int wb = (b.second->alt ? 2 : 0) + (b.second->hd ? 1 : 0);
        if (wa != wb)
            return wa < wb;
        return a.first.path < b.first.path;
    });
    QList<Candidate> result;
    for (const auto &p : list)
        result << p.first;
    return result;
}

std::optional<QString> LogoIndex::match(const QString &name, const Hints &hints) const
{
    const QString full = compact(name);
    if (full.isEmpty())
        return std::nullopt;
    const bool hinted = std::any_of(hints.countries.cbegin(), hints.countries.cend(), [](int w) { return w > 0; });
    auto pick = [&](const QList<Entry> &entries, bool weak) -> std::optional<QString> {
        const QList<Candidate> ranked = rank(entries, hints);
        if (ranked.isEmpty())
            return std::nullopt;
        const Candidate &best = ranked.first();
        // The broadcast points to this country.
        if (hints.countries.value(best.country) > 0)
            return best.path;
        // It points elsewhere: rather no logo than a foreign one.
        if (hinted)
            return std::nullopt;
        // Nothing known: the own country, or a regional pool for a full name.
        if (best.country == hints.localCountry || (!weak && best.score > 0))
            return best.path;
        return std::nullopt;
    };
    if (const auto it = m_byKey.constFind(full); it != m_byKey.constEnd())
        return pick(*it, false);

    // "NDR FS SH" -> "NDR": drop words from the end, for regional variants.
    QString plain = name;
    plain.replace(QRegularExpression(u"\\([^)]*\\)\\s*$"_s), QString());
    QStringList words = plain.split(QRegularExpression(u"[\\s_-]+"_s), Qt::SkipEmptyParts);
    while (words.size() > 1) {
        words.removeLast();
        const QString key = compact(words.join(u' '));
        if (key.size() < 2)
            break;
        if (const auto it = m_byKey.constFind(key); it != m_byKey.constEnd())
            return pick(*it, true);
    }
    return std::nullopt;
}

QString LogoIndex::dominantCountry(const QStringList &names) const
{
    QHash<QString, int> votes;
    int total = 0;
    for (const QString &name : names) {
        const auto it = m_byKey.constFind(compact(name));
        if (it == m_byKey.constEnd())
            continue;
        QSet<QString> countries;
        for (const Entry &e : *it) {
            if (!RegionCodes.contains(e.country))
                countries.insert(e.country);
        }
        if (countries.size() != 1)
            continue;
        ++votes[*countries.cbegin()];
        ++total;
    }
    QString best;
    for (auto it = votes.cbegin(); it != votes.cend(); ++it) {
        if (best.isEmpty() || it.value() > votes.value(best))
            best = it.key();
    }
    if (best.isEmpty() || votes.value(best) < 3 || votes.value(best) * 2 <= total)
        return {};
    return best;
}

QList<LogoIndex::Candidate> LogoIndex::candidates(const QString &name, const Hints &hints) const
{
    QList<Entry> entries;
    const QString full = compact(name);
    for (auto it = m_byKey.cbegin(); it != m_byKey.cend(); ++it) {
        if (!full.isEmpty() && (it.key() == full || (full.startsWith(it.key()) && it.key().size() >= 2)
                                || (it.key().startsWith(full) && full.size() >= 3)))
            entries << *it;
    }
    QList<Candidate> ranked = rank(entries, hints);
    // Exact name matches first.
    std::stable_partition(ranked.begin(), ranked.end(), [&](const Candidate &c) {
        for (const Entry &e : m_byKey.value(full))
            if (e.path == c.path)
                return true;
        return false;
    });
    if (ranked.size() > 60)
        ranked.resize(60);
    return ranked;
}

QStringList LogoIndex::search(const QString &text, int limit) const
{
    const QString key = compact(text);
    QStringList result;
    if (key.size() < 2)
        return result;
    for (auto it = m_byKey.cbegin(); it != m_byKey.cend() && result.size() < limit; ++it) {
        if (it.key().contains(key)) {
            for (const Entry &e : *it)
                result << e.path;
        }
    }
    std::sort(result.begin(), result.end());
    if (result.size() > limit)
        result.resize(limit);
    return result;
}

// --- LogoProvider ---

LogoProvider::LogoProvider(QObject *parent) : QObject(parent)
{
    m_enabled = QSettings().value(u"logos/enabled"_s, false).toBool();
    m_localCountry = QLocale::territoryToCode(QLocale::system().territory());
    m_changedTimer.setSingleShot(true);
    m_changedTimer.setInterval(300);
    connect(&m_changedTimer, &QTimer::timeout, this, &LogoProvider::logosChanged);
    if (m_enabled)
        loadIndex();
}

void LogoProvider::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    QSettings().setValue(u"logos/enabled"_s, enabled);
    if (enabled)
        loadIndex();
    emit enabledChanged();
    emit logosChanged();
}

QString LogoProvider::cacheDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/logos"_s;
}

QString LogoProvider::remoteUrl(const QString &path)
{
    QStringList parts = path.split(u'/');
    for (QString &p : parts)
        p = QString::fromLatin1(QUrl::toPercentEncoding(p));
    return u"https://raw.githubusercontent.com/"_s + Repository + u"/main/"_s + parts.join(u'/');
}

void LogoProvider::loadIndex()
{
    QFile f(cacheDir() + u"/index.json"_s);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        QStringList paths;
        for (const QJsonValue &v : o.value(u"paths"_s).toArray())
            paths << v.toString();
        m_index.setPaths(paths);
        m_indexTime = QDateTime::fromString(o.value(u"fetched"_s).toString(), Qt::ISODate);
        m_resolved.clear();
        updateListCountry();
        emit readyChanged();
    }
    if (m_index.isEmpty() || !m_indexTime.isValid()
        || m_indexTime.daysTo(QDateTime::currentDateTimeUtc()) >= IndexMaxAgeDays)
        fetchIndex();
}

void LogoProvider::fetchIndex()
{
    if (m_fetchingIndex)
        return;
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    m_fetchingIndex = true;
    m_status = tr("Loading the logo list…");
    emit readyChanged();
    QNetworkRequest request(QUrl(u"https://api.github.com/repos/"_s + Repository + u"/git/trees/main?recursive=1"_s));
    request.setHeader(QNetworkRequest::UserAgentHeader, u"qsatip"_s);
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(30000);
    QNetworkReply *reply = m_nam->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_fetchingIndex = false;
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        QStringList paths;
        for (const QJsonValue &v : o.value(u"tree"_s).toArray()) {
            const QString path = v.toObject().value(u"path"_s).toString();
            if (path.startsWith(u"countries/") && path.endsWith(u".png"))
                paths << path;
        }
        if (reply->error() != QNetworkReply::NoError || paths.isEmpty()) {
            qCWarning(lcLogos) << "logo list:" << reply->errorString();
            m_status = tr("The logo list could not be loaded: %1").arg(reply->errorString());
            emit readyChanged();
            return;
        }
        m_index.setPaths(paths);
        m_indexTime = QDateTime::currentDateTimeUtc();
        m_status.clear();
        m_resolved.clear();
        m_failed.clear();
        QDir().mkpath(cacheDir());
        QSaveFile f(cacheDir() + u"/index.json"_s);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(QJsonObject{{u"fetched"_s, m_indexTime.toString(Qt::ISODate)},
                                              {u"paths"_s, QJsonArray::fromStringList(paths)}})
                        .toJson(QJsonDocument::Compact));
            f.commit();
        }
        qCInfo(lcLogos) << "logo list:" << m_index.size() << "logos";
        updateListCountry();
        emit readyChanged();
        emit logosChanged();
    });
}

QString LogoProvider::resolve(const Channel &channel) const
{
    if (channel.logo == u"none")
        return {};
    if (!channel.logo.isEmpty())
        return channel.logo;
    const QString id = channel.originalName + u'|' + channel.name + u'|' + channel.serviceRef;
    const auto it = m_resolved.constFind(id);
    if (it != m_resolved.constEnd())
        return *it;
    const LogoIndex::Hints hints = LogoIndex::hintsFor(channel, m_localCountry, m_listCountry);
    auto path = m_index.match(channel.originalName, hints);
    if (!path && channel.renamed())
        path = m_index.match(channel.name, hints);
    m_resolved.insert(id, path.value_or(QString()));
    return path.value_or(QString());
}

QString LogoProvider::logoFor(const Channel &channel)
{
    if (!m_enabled || (m_index.isEmpty() && channel.logo.isEmpty()))
        return {};
    const QString path = resolve(channel);
    if (path.isEmpty())
        return {};
    const QString file = cacheDir() + u'/' + path;
    if (QFile::exists(file))
        return QUrl::fromLocalFile(file).toString();
    download(path);
    return {};
}

QVariantList LogoProvider::candidatesFor(const Channel &channel) const
{
    QVariantList list;
    const LogoIndex::Hints hints = LogoIndex::hintsFor(channel, m_localCountry, m_listCountry);
    for (const LogoIndex::Candidate &c : m_index.candidates(channel.originalName, hints))
        list << QVariantMap{{u"path"_s, c.path}, {u"url"_s, remoteUrl(c.path)}, {u"country"_s, c.country}};
    return list;
}

QVariantList LogoProvider::search(const QString &text) const
{
    QVariantList list;
    for (const QString &path : m_index.search(text)) {
        QString file = path.section(u'/', -1);
        list << QVariantMap{{u"path"_s, path}, {u"url"_s, remoteUrl(path)}, {u"country"_s, file.chopped(4).section(u'-', -1)}};
    }
    return list;
}

void LogoProvider::clearCache()
{
    QDir(cacheDir()).removeRecursively();
    m_index = LogoIndex();
    m_resolved.clear();
    m_failed.clear();
    emit readyChanged();
    emit logosChanged();
    if (m_enabled)
        fetchIndex();
}

void LogoProvider::setChannelNames(const QStringList &names)
{
    if (names == m_channelNames)
        return;
    m_channelNames = names;
    updateListCountry();
}

void LogoProvider::updateListCountry()
{
    const QString country = m_index.dominantCountry(m_channelNames);
    if (country == m_listCountry)
        return;
    m_listCountry = country;
    qCInfo(lcLogos) << "channel list country:" << (country.isEmpty() ? u"unclear"_s : country);
    m_resolved.clear();
    if (!m_changedTimer.isActive())
        m_changedTimer.start();
}

void LogoProvider::download(const QString &path)
{
    if (m_pending.contains(path) || m_failed.contains(path))
        return;
    m_pending.insert(path);
    m_queue << path;
    pump();
}

void LogoProvider::pump()
{
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    while (m_running < 4 && !m_queue.isEmpty()) {
        const QString path = m_queue.takeFirst();
        ++m_running;
        QNetworkRequest request{QUrl(remoteUrl(path))};
        request.setHeader(QNetworkRequest::UserAgentHeader, u"qsatip"_s);
        request.setTransferTimeout(20000);
        QNetworkReply *reply = m_nam->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
            reply->deleteLater();
            --m_running;
            m_pending.remove(path);
            const QByteArray data = reply->readAll();
            if (reply->error() != QNetworkReply::NoError || !data.startsWith("\x89PNG")) {
                qCInfo(lcLogos) << "logo" << path << reply->errorString();
                m_failed.insert(path);
            } else {
                const QString file = cacheDir() + u'/' + path;
                QDir().mkpath(QFileInfo(file).absolutePath());
                QSaveFile f(file);
                if (f.open(QIODevice::WriteOnly)) {
                    f.write(data);
                    f.commit();
                }
                if (!m_changedTimer.isActive())
                    m_changedTimer.start();
            }
            pump();
        });
    }
}
