// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/m3u.h>

#include <QHostAddress>
#include <QRegularExpression>
#include <QStringDecoder>

namespace satip {

namespace {

QString decode(const QByteArray &data)
{
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = utf8(data);
    if (utf8.hasError())
        text = QString::fromLatin1(data);
    if (text.startsWith(QChar(0xfeff)))
        text.remove(0, 1);
    return text;
}

// Title after the first comma that is not inside quotes, so attributes like
// tvg-name="a, b" do not split the name.
QString extinfTitle(QStringView line)
{
    bool quoted = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        if (line[i] == u'"')
            quoted = !quoted;
        else if (line[i] == u',' && !quoted)
            return line.mid(i + 1).trimmed().toString();
    }
    return {};
}

bool usableHost(const QString &authority)
{
    if (authority.isEmpty() || authority.contains(u'#') || authority.startsWith(u'@'))
        return false;
    QString host = authority;
    if (const qsizetype at = host.lastIndexOf(u'@'); at >= 0)
        host = host.mid(at + 1);
    if (host.startsWith(u'['))
        return host.contains(u']');
    if (const qsizetype colon = host.indexOf(u':'); colon >= 0)
        host.truncate(colon);
    static const QRegularExpression hostname(QStringLiteral("^[A-Za-z0-9.-]+$"));
    return hostname.match(host).hasMatch();
}

void resolveUrl(M3uEntry &e, const QUrl &serverUrl)
{
    static const QRegularExpression urlRe(QStringLiteral("^([A-Za-z][A-Za-z0-9+.-]*)://([^/?]*)([^?]*)(\\?.*)?$"));
    const QRegularExpressionMatch m = urlRe.match(e.rawUrl);
    if (!m.hasMatch()) {
        e.url = QUrl(e.rawUrl);
        return;
    }

    const QString scheme = m.captured(1).toLower();
    QString authority = m.captured(2);
    const QString path = m.captured(3);
    const QString query = m.captured(4);

    if (scheme == u"rtsp")
        e.type = M3uEntry::Type::Rtsp;
    else if (scheme == u"rtp")
        e.type = M3uEntry::Type::Rtp;
    else if (scheme == u"http" || scheme == u"https")
        e.type = M3uEntry::Type::Http;

    if (!usableHost(authority) && !serverUrl.host().isEmpty()) {
        authority = serverUrl.host();
        if (authority.contains(u':'))
            authority = u'[' + authority + u']';
    }

    e.url = QUrl(scheme + QStringLiteral("://") + authority + path + query);

    if (path.startsWith(QLatin1String("/stream="))) {
        bool ok = false;
        const int id = QStringView(path).mid(8).toInt(&ok);
        if (ok)
            e.streamId = id;
    }
    if (!query.isEmpty() && e.type != M3uEntry::Type::Rtp)
        e.tune = TuneRequest::fromQuery(QStringView(query).mid(1));
}

}

QList<M3uEntry> parseM3u(const QByteArray &data, const QUrl &serverUrl)
{
    static const QRegularExpression lcnRe(QStringLiteral("^(\\d+)\\.\\s*(.*)$"));
    static const QRegularExpression radioRe(QStringLiteral("\\bradio\\s*=\\s*\"?true\\b"),
                                            QRegularExpression::CaseInsensitiveOption);

    QList<M3uEntry> entries;
    std::optional<M3uEntry> pending;

    const QString text = decode(data);
    for (QStringView raw : QStringView(text).split(u'\n')) {
        const QStringView line = raw.trimmed();
        if (line.isEmpty())
            continue;

        if (line.startsWith(u"#EXTINF:", Qt::CaseInsensitive)) {
            M3uEntry e;
            const QString title = extinfTitle(line.mid(8));
            // The attributes stand before the title.
            e.radio = radioRe.match(line.mid(8).chopped(title.size()).toString()).hasMatch();
            const QRegularExpressionMatch m = lcnRe.match(title);
            if (m.hasMatch()) {
                e.lcn = m.captured(1).toInt();
                e.name = m.captured(2).trimmed();
            } else {
                e.name = title;
            }
            pending = e;
            continue;
        }
        if (line.startsWith(u'#'))
            continue;

        M3uEntry e = pending.value_or(M3uEntry{});
        pending.reset();
        e.rawUrl = line.toString();
        resolveUrl(e, serverUrl);
        entries.append(e);
    }
    return entries;
}

}
