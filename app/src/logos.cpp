// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "logos.h"

#include "channelstore.h"

#include <satip/tunerequest.h>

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
#include <QUrl>
#include <QUrlQuery>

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

namespace {

struct Country
{
    int number; // ISO 3166 numeric, as in a terrestrial network id
    const char *iso3;
    const char *code; // in the collection
};

const Country Countries[]{
    {8, "ALB", "al"},   {32, "ARG", "ar"},  {36, "AUS", "au"},  {40, "AUT", "at"},  {56, "BEL", "be"},
    {76, "BRA", "br"},  {100, "BGR", "bg"}, {124, "CAN", "ca"}, {152, "CHL", "cl"}, {188, "CRI", "cr"},
    {191, "HRV", "hr"}, {196, "CYP", "cy"}, {203, "CZE", "cz"}, {208, "DNK", "dk"}, {233, "EST", "ee"},
    {246, "FIN", "fi"}, {250, "FRA", "fr"}, {276, "DEU", "de"}, {300, "GRC", "gr"}, {344, "HKG", "hk"},
    {348, "HUN", "hu"}, {352, "ISL", "is"}, {356, "IND", "in"}, {360, "IDN", "id"}, {372, "IRL", "ie"},
    {376, "ISR", "il"}, {380, "ITA", "it"}, {422, "LBN", "lb"}, {428, "LVA", "lv"}, {438, "LIE", "li"},
    {440, "LTU", "lt"}, {442, "LUX", "lu"}, {458, "MYS", "my"}, {470, "MLT", "mt"}, {484, "MEX", "mx"},
    {528, "NLD", "nl"}, {554, "NZL", "nz"}, {578, "NOR", "no"}, {608, "PHL", "ph"}, {616, "POL", "pl"},
    {620, "PRT", "pt"}, {642, "ROU", "ro"}, {643, "RUS", "ru"}, {688, "SRB", "rs"}, {702, "SGP", "sg"},
    {703, "SVK", "sk"}, {705, "SVN", "si"}, {710, "ZAF", "za"}, {724, "ESP", "es"}, {752, "SWE", "se"},
    {756, "CHE", "ch"}, {784, "ARE", "ae"}, {792, "TUR", "tr"}, {804, "UKR", "ua"}, {826, "GBR", "uk"},
    {840, "USA", "us"}};

}

QString LogoIndex::countryOfNetwork(quint16 onid)
{
    if (onid < 0x2000 || onid > 0x21ff)
        return {};
    for (const Country &c : Countries) {
        if (c.number == onid - 0x2000)
            return QString::fromLatin1(c.code);
    }
    return {};
}

QString LogoIndex::countryOfIso3(const QString &code)
{
    const QByteArray upper = code.toUpper().toLatin1();
    for (const Country &c : Countries) {
        if (upper == c.iso3)
            return QString::fromLatin1(c.code);
    }
    return {};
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

QMap<QString, QString> LogoIndex::countries() const
{
    QMap<QString, QString> result;
    for (const QList<Entry> &entries : m_byKey) {
        for (const Entry &e : entries) {
            if (RegionCodes.contains(e.country) || result.contains(e.country))
                continue;
            const QStringList parts = e.path.split(u'/');
            if (parts.size() >= 3 && parts[0] == u"countries")
                result.insert(e.country, parts[1]);
        }
    }
    return result;
}

// --- LogoProvider ---

LogoProvider::LogoProvider(QObject *parent) : QObject(parent)
{
    m_enabled = QSettings().value(u"logos/enabled"_s, false).toBool();
    m_localCountry = QLocale::territoryToCode(QLocale::system().territory());
    m_country = QSettings().value(u"logos/country"_s).toString();
    const QVariantMap saved = QSettings().value(u"logos/broadcastCountries"_s).toMap();
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        m_broadcastCountries.insert(it.key(), it.value().toString());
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
    const QString id = channel.originalName + u'|' + channel.name + u'|' + channel.serviceRef + u'|' + channel.url;
    const auto it = m_resolved.constFind(id);
    if (it != m_resolved.constEnd())
        return *it;
    const LogoIndex::Hints hints = LogoIndex::hintsFor(channel, m_localCountry, areaCountry(channel));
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
    const LogoIndex::Hints hints = LogoIndex::hintsFor(channel, m_localCountry, areaCountry(channel));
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

void LogoProvider::setServer(const QString &uuid)
{
    if (uuid == m_server)
        return;
    m_server = uuid;
    m_resolved.clear();
    emit countryChanged();
}

void LogoProvider::setCountry(const QString &country)
{
    if (country == m_country)
        return;
    m_country = country;
    QSettings().setValue(u"logos/country"_s, country);
    qCInfo(lcLogos) << "logo country:" << (country.isEmpty() ? u"automatic"_s : country);
    m_resolved.clear();
    emit countryChanged();
    if (!m_changedTimer.isActive())
        m_changedTimer.start();
}

QString LogoProvider::automaticCountry() const
{
    // The time table of any satellite of the server, the first found.
    const QString prefix = m_server + u'/';
    for (auto it = m_broadcastCountries.cbegin(); !m_server.isEmpty() && it != m_broadcastCountries.cend(); ++it) {
        if (it.key().startsWith(prefix))
            return it.value();
    }
    if (!m_listCountry.isEmpty())
        return m_listCountry;
    return m_localCountry.toLower() == u"gb" ? u"uk"_s : m_localCountry.toLower();
}

QString LogoProvider::countryName(const QString &code)
{
    const QLocale::Territory t = QLocale::codeToTerritory(code == u"uk" ? u"GB"_s : code.toUpper());
    return t == QLocale::AnyTerritory ? code : QLocale::territoryToString(t);
}

QVariantList LogoProvider::countries() const
{
    QList<std::pair<QString, QString>> list;
    const QMap<QString, QString> found = m_index.countries();
    for (auto it = found.cbegin(); it != found.cend(); ++it) {
        QString name = countryName(it.key());
        if (name == it.key()) {
            // Not a code QLocale knows: the folder, "south-africa" -> "South Africa".
            QStringList words = it.value().split(u'-');
            for (QString &w : words)
                w[0] = w[0].toUpper();
            name = words.join(u' ');
        }
        list.push_back({name, it.key()});
    }
    std::sort(list.begin(), list.end());
    QVariantList result;
    for (const auto &[name, code] : list)
        result << QVariantMap{{u"code"_s, code}, {u"name"_s, name}};
    return result;
}

int LogoProvider::sourceOf(const satip::TuneRequest &tune)
{
    using satip::DeliverySystem;
    const bool satellite = !tune.msys || *tune.msys == DeliverySystem::DvbS || *tune.msys == DeliverySystem::DvbS2;
    return satellite && (tune.src || tune.pol) ? tune.src.value_or(1) : 0;
}

void LogoProvider::setBroadcastCountry(const QString &server, const satip::TuneRequest &tune, const QString &iso3)
{
    const QString country = LogoIndex::countryOfIso3(iso3);
    if (server.isEmpty() || country.isEmpty())
        return;
    const QString key = server + u'/' + QString::number(sourceOf(tune));
    if (m_broadcastCountries.value(key) == country)
        return;
    m_broadcastCountries.insert(key, country);
    qCInfo(lcLogos) << "country from the time table:" << country << "for" << key;
    QVariantMap saved;
    for (auto it = m_broadcastCountries.cbegin(); it != m_broadcastCountries.cend(); ++it)
        saved.insert(it.key(), it.value());
    QSettings().setValue(u"logos/broadcastCountries"_s, saved);
    m_resolved.clear();
    emit countryChanged();
    if (!m_changedTimer.isActive())
        m_changedTimer.start();
}

// Where the channel is watched: the network's time table, else the list.
QString LogoProvider::areaCountry(const Channel &channel) const
{
    if (!m_country.isEmpty())
        return m_country;
    if (!m_server.isEmpty() && !m_broadcastCountries.isEmpty()) {
        std::optional<satip::TuneRequest> tune;
        if (channel.service)
            tune = channel.service->tune;
        else if (!channel.url.isEmpty())
            tune = satip::TuneRequest::fromQuery(QUrl(channel.url).query(QUrl::FullyDecoded));
        if (tune) {
            const QString country = m_broadcastCountries.value(m_server + u'/' + QString::number(sourceOf(*tune)));
            if (!country.isEmpty())
                return country;
        }
    }
    return m_listCountry;
}

void LogoProvider::updateListCountry()
{
    const QString country = m_index.dominantCountry(m_channelNames);
    if (country == m_listCountry)
        return;
    m_listCountry = country;
    qCInfo(lcLogos) << "channel list country:" << (country.isEmpty() ? u"unclear"_s : country);
    m_resolved.clear();
    emit countryChanged();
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
