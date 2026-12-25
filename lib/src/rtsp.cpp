// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/rtsp.h>

namespace satip {

namespace {

std::optional<PortPair> parsePortPair(QByteArrayView value)
{
    const QByteArray v = QByteArray(value.data(), value.size()).trimmed();
    const qsizetype dash = v.indexOf('-');
    bool ok1 = false;
    bool ok2 = true;
    const uint first = (dash < 0 ? v : v.left(dash)).toUInt(&ok1);
    uint second = first + 1;
    if (dash >= 0)
        second = v.mid(dash + 1).toUInt(&ok2);
    if (!ok1 || !ok2 || first > 65535 || second > 65535)
        return std::nullopt;
    return PortPair(static_cast<quint16>(first), static_cast<quint16>(second));
}

QByteArray portPair(const PortPair &p)
{
    return QByteArray::number(p.first) + '-' + QByteArray::number(p.second);
}

bool equalsNoCase(QByteArrayView a, QByteArrayView b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

}

QByteArray Transport::toString() const
{
    QList<QByteArray> parts{profile, mode == Mode::Multicast ? QByteArray("multicast") : QByteArray("unicast")};
    if (!destination.isNull())
        parts.append("destination=" + destination.toString().toLatin1());
    if (!source.isNull())
        parts.append("source=" + source.toString().toLatin1());
    if (clientPort)
        parts.append("client_port=" + portPair(*clientPort));
    if (serverPort)
        parts.append("server_port=" + portPair(*serverPort));
    if (port)
        parts.append("port=" + portPair(*port));
    if (ttl)
        parts.append("ttl=" + QByteArray::number(*ttl));
    if (interleaved)
        parts.append("interleaved=" + portPair(*interleaved));
    parts.append(other);
    return parts.join(';');
}

std::optional<Transport> Transport::parse(QByteArrayView value)
{
    const QList<QByteArray> parts = QByteArray(value.data(), value.size()).split(';');
    Transport t;
    t.profile = parts.value(0).trimmed();
    if (!t.profile.toUpper().startsWith("RTP/AVP"))
        return std::nullopt;

    for (qsizetype i = 1; i < parts.size(); ++i) {
        const QByteArray part = parts[i].trimmed();
        if (part.isEmpty())
            continue;
        const qsizetype eq = part.indexOf('=');
        const QByteArray name = (eq < 0 ? part : part.left(eq)).trimmed().toLower();
        const QByteArray val = eq < 0 ? QByteArray() : part.mid(eq + 1).trimmed();

        bool ok = true;
        if (name == "unicast") {
            t.mode = Mode::Unicast;
        } else if (name == "multicast") {
            t.mode = Mode::Multicast;
        } else if (name == "destination") {
            ok = t.destination.setAddress(QString::fromLatin1(val));
        } else if (name == "source") {
            ok = t.source.setAddress(QString::fromLatin1(val));
        } else if (name == "client_port") {
            t.clientPort = parsePortPair(val);
            ok = t.clientPort.has_value();
        } else if (name == "server_port") {
            t.serverPort = parsePortPair(val);
            ok = t.serverPort.has_value();
        } else if (name == "port") {
            t.port = parsePortPair(val);
            ok = t.port.has_value();
        } else if (name == "interleaved") {
            t.interleaved = parsePortPair(val);
            ok = t.interleaved.has_value();
        } else if (name == "ttl") {
            const int v = val.toInt(&ok);
            if (ok)
                t.ttl = v;
        } else {
            t.other.append(part);
        }
        // A value we cannot read is kept as it came rather than failing the header.
        if (!ok)
            t.other.append(part);
    }
    return t;
}

std::optional<SessionHeader> SessionHeader::parse(QByteArrayView value)
{
    const QList<QByteArray> parts = QByteArray(value.data(), value.size()).split(';');
    SessionHeader s;
    s.id = parts.value(0).trimmed();
    if (s.id.isEmpty())
        return std::nullopt;
    for (qsizetype i = 1; i < parts.size(); ++i) {
        const QByteArray part = parts[i].trimmed();
        const qsizetype eq = part.indexOf('=');
        if (eq < 0 || part.left(eq).trimmed().toLower() != "timeout")
            continue;
        bool ok = false;
        const int timeout = part.mid(eq + 1).trimmed().toInt(&ok);
        if (ok && timeout >= 0) {
            s.timeout = timeout;
            s.timeoutGiven = true;
        }
    }
    return s;
}

QByteArray RtspHeaders::value(QByteArrayView name) const
{
    for (const auto &[n, v] : m_list) {
        if (equalsNoCase(n, name))
            return v;
    }
    return {};
}

bool RtspHeaders::contains(QByteArrayView name) const
{
    for (const auto &entry : m_list) {
        if (equalsNoCase(entry.first, name))
            return true;
    }
    return false;
}

std::optional<int> RtspResponse::cseq() const
{
    bool ok = false;
    const int v = headers.value("CSeq").trimmed().toInt(&ok);
    return ok ? std::optional<int>(v) : std::nullopt;
}

std::optional<SessionHeader> RtspResponse::session() const
{
    if (!headers.contains("Session"))
        return std::nullopt;
    return SessionHeader::parse(headers.value("Session"));
}

std::optional<int> RtspResponse::streamId() const
{
    bool ok = false;
    const int v = headers.value("com.ses.streamID").trimmed().toInt(&ok);
    return ok ? std::optional<int>(v) : std::nullopt;
}

std::optional<Transport> RtspResponse::transport() const
{
    if (!headers.contains("Transport"))
        return std::nullopt;
    return Transport::parse(headers.value("Transport"));
}

void RtspResponseParser::reset()
{
    m_buffer.clear();
    m_response = {};
    m_frame = {};
    m_error.clear();
}

RtspResponseParser::Result RtspResponseParser::next()
{
    static const QByteArray statusPrefix("RTSP/");

    // Skip anything that is neither a frame nor a status line, a line at a time.
    for (;;) {
        if (m_buffer.isEmpty())
            return Result::NeedMore;
        if (m_buffer.at(0) == '$') {
            if (m_buffer.size() < 4)
                return Result::NeedMore;
            const int length = (static_cast<quint8>(m_buffer.at(2)) << 8) | static_cast<quint8>(m_buffer.at(3));
            if (m_buffer.size() < 4 + length)
                return Result::NeedMore;
            m_frame.channel = static_cast<quint8>(m_buffer.at(1));
            m_frame.data = m_buffer.mid(4, length);
            m_buffer.remove(0, 4 + length);
            return Result::Interleaved;
        }
        if (m_buffer.startsWith(statusPrefix))
            break;
        if (m_buffer.size() < statusPrefix.size() && statusPrefix.startsWith(m_buffer))
            return Result::NeedMore;
        const qsizetype nl = m_buffer.indexOf('\n');
        if (nl < 0) {
            if (m_buffer.size() > MaxHeaderSize) {
                m_error = QStringLiteral("garbage on the connection");
                m_buffer.clear();
                return Result::Error;
            }
            return Result::NeedMore;
        }
        m_buffer.remove(0, nl + 1);
    }

    const qsizetype crlf = m_buffer.indexOf("\r\n\r\n");
    const qsizetype lf = m_buffer.indexOf("\n\n");
    qsizetype headerEnd = -1;
    qsizetype separator = 0;
    if (crlf >= 0 && (lf < 0 || crlf < lf)) {
        headerEnd = crlf;
        separator = 4;
    } else if (lf >= 0) {
        headerEnd = lf;
        separator = 2;
    }
    if (headerEnd < 0) {
        if (m_buffer.size() > MaxHeaderSize) {
            m_error = QStringLiteral("response header too large");
            m_buffer.clear();
            return Result::Error;
        }
        return Result::NeedMore;
    }

    const QList<QByteArray> lines = m_buffer.left(headerEnd).split('\n');
    RtspResponse response;

    const QByteArray statusLine = lines.first().trimmed();
    const qsizetype sp1 = statusLine.indexOf(' ');
    const qsizetype sp2 = sp1 < 0 ? -1 : statusLine.indexOf(' ', sp1 + 1);
    bool ok = false;
    response.status = statusLine.mid(sp1 + 1, sp2 < 0 ? -1 : sp2 - sp1 - 1).toInt(&ok);
    if (sp1 < 0 || !ok) {
        m_error = QStringLiteral("bad status line: %1").arg(QString::fromLatin1(statusLine));
        m_buffer.remove(0, headerEnd + separator);
        return Result::Error;
    }
    if (sp2 >= 0)
        response.reason = QString::fromUtf8(statusLine.mid(sp2 + 1));

    QList<QPair<QByteArray, QByteArray>> headers;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray &raw = lines[i];
        if (!raw.isEmpty() && (raw.at(0) == ' ' || raw.at(0) == '\t') && !headers.isEmpty()) {
            headers.last().second += ' ' + raw.trimmed();
            continue;
        }
        const QByteArray line = raw.trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        headers.append({line.left(colon).trimmed(), line.mid(colon + 1).trimmed()});
    }
    for (const auto &[name, value] : headers)
        response.headers.add(name, value);

    const qsizetype bodyStart = headerEnd + separator;
    if (response.headers.contains("Content-Length")) {
        const qsizetype length = response.headers.value("Content-Length").trimmed().toLongLong(&ok);
        if (!ok || length < 0 || length > MaxBodySize) {
            m_error = QStringLiteral("bad Content-Length");
            m_buffer.remove(0, bodyStart);
            return Result::Error;
        }
        if (m_buffer.size() < bodyStart + length)
            return Result::NeedMore;
        response.body = m_buffer.mid(bodyStart, length);
        m_buffer.remove(0, bodyStart + length);
    } else {
        // RTSP says no Content-Length means no body, but servers send error
        // parameters without it (the spec's own 503 example does).
        qsizetype bodyEnd = bodyStart;
        if (response.status >= 400) {
            const qsizetype nextStatus = m_buffer.indexOf(statusPrefix, bodyStart);
            const qsizetype nextFrame = m_buffer.indexOf('$', bodyStart);
            bodyEnd = m_buffer.size();
            if (nextStatus >= 0)
                bodyEnd = nextStatus;
            if (nextFrame >= 0 && nextFrame < bodyEnd)
                bodyEnd = nextFrame;
            response.body = m_buffer.mid(bodyStart, bodyEnd - bodyStart).trimmed();
        }
        m_buffer.remove(0, bodyEnd);
    }

    m_response = std::move(response);
    return Result::Response;
}

QByteArray RtspRequest::serialize(int cseq) const
{
    QByteArray out = method + ' ' + uri + " RTSP/1.0\r\n";
    out += "CSeq: " + QByteArray::number(cseq) + "\r\n";
    for (const auto &[name, value] : headers.list())
        out += name + ": " + value + "\r\n";
    out += "\r\n";
    return out;
}

QByteArray rtspUri(const QString &host, quint16 port, std::optional<int> streamId, const QString &query)
{
    QByteArray h = host.toUtf8();
    if (h.contains(':') && !h.startsWith('['))
        h = '[' + h + ']';
    QByteArray uri = "rtsp://" + h + ':' + QByteArray::number(port) + '/';
    if (streamId)
        uri += "stream=" + QByteArray::number(*streamId);
    if (!query.isEmpty())
        uri += '?' + query.toUtf8();
    return uri;
}

}
