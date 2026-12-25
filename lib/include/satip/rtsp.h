// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/error.h>
#include <satip/satip_export.h>

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QPair>
#include <QString>

#include <optional>

namespace satip {

using PortPair = QPair<quint16, quint16>;

// The Transport header (spec 3.5.2), plus interleaved for RTP over TCP.
struct SATIP_EXPORT Transport
{
    enum class Mode { Unicast, Multicast };

    QByteArray profile = "RTP/AVP"; // "RTP/AVP/TCP" for interleaved
    Mode mode = Mode::Unicast;
    QHostAddress destination;
    QHostAddress source;
    std::optional<PortPair> clientPort;
    std::optional<PortPair> serverPort;
    std::optional<PortPair> port; // multicast
    std::optional<PortPair> interleaved;
    std::optional<int> ttl;
    QList<QByteArray> other; // parameters not listed above, kept as they came

    QByteArray toString() const;
    static std::optional<Transport> parse(QByteArrayView value);
};

// "Session: <id>;timeout=<s>". The timeout is 60 s when missing.
struct SATIP_EXPORT SessionHeader
{
    QByteArray id;
    int timeout = 60;
    bool timeoutGiven = false;

    static std::optional<SessionHeader> parse(QByteArrayView value);
};

class SATIP_EXPORT RtspHeaders
{
public:
    void add(const QByteArray &name, const QByteArray &value) { m_list.append({name, value}); }
    // Case-insensitive; the first match.
    QByteArray value(QByteArrayView name) const;
    bool contains(QByteArrayView name) const;
    const QList<QPair<QByteArray, QByteArray>> &list() const { return m_list; }

private:
    QList<QPair<QByteArray, QByteArray>> m_list;
};

struct SATIP_EXPORT RtspResponse
{
    int status = 0;
    QString reason;
    RtspHeaders headers;
    QByteArray body;

    std::optional<int> cseq() const;
    std::optional<SessionHeader> session() const;
    std::optional<int> streamId() const; // com.ses.streamID
    std::optional<Transport> transport() const;
    Error error() const { return Error::fromStatus(status, reason, body); }
};

struct SATIP_EXPORT InterleavedFrame
{
    quint8 channel = 0;
    QByteArray data;
};

// Splits a byte stream from an RTSP connection into responses and, for RTP
// over TCP, interleaved frames. Lenient: LF-only line ends, no space after
// the colon, and a 4xx/5xx body without Content-Length when it came in the
// same read as the headers.
class SATIP_EXPORT RtspResponseParser
{
public:
    enum class Result { NeedMore, Response, Interleaved, Error };

    void append(const QByteArray &data) { m_buffer.append(data); }
    Result next();

    RtspResponse takeResponse() { return std::move(m_response); }
    InterleavedFrame takeFrame() { return std::move(m_frame); }
    QString errorString() const { return m_error; }
    void reset();

    static constexpr qsizetype MaxHeaderSize = 64 * 1024;
    static constexpr qsizetype MaxBodySize = 1024 * 1024;

private:
    QByteArray m_buffer;
    RtspResponse m_response;
    InterleavedFrame m_frame;
    QString m_error;
};

struct SATIP_EXPORT RtspRequest
{
    QByteArray method;
    QByteArray uri;
    RtspHeaders headers;

    QByteArray serialize(int cseq) const;
};

// rtsp://host:port/[stream=<id>][?query] (spec 3.5.10).
SATIP_EXPORT QByteArray rtspUri(const QString &host, quint16 port, std::optional<int> streamId = std::nullopt,
                                const QString &query = {});

}
