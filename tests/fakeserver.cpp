// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"

#include <QNetworkDatagram>
#include <QTcpSocket>
#include <QtEndian>

#include <algorithm>

FakeSsdpResponder::FakeSsdpResponder(QObject *parent) : QObject(parent)
{
    m_socket.bind(QHostAddress::LocalHost, 0);
    connect(&m_socket, &QUdpSocket::readyRead, this, &FakeSsdpResponder::read);
}

void FakeSsdpResponder::read()
{
    while (m_socket.hasPendingDatagrams()) {
        const QNetworkDatagram d = m_socket.receiveDatagram();
        if (!d.data().startsWith("M-SEARCH"))
            continue;
        ++m_searches;
        if (!answer)
            continue;
        const QByteArray reply = "HTTP/1.1 200 OK\r\n"
                                 "CACHE-CONTROL: max-age=" + QByteArray::number(maxAge) + "\r\n"
                                 "EXT:\r\n"
                                 "LOCATION: " + location + "\r\n"
                                 "SERVER: Linux/1.0 UPnP/1.1 Fake/1.0\r\n"
                                 "ST: urn:ses-com:device:SatIPServer:1\r\n"
                                 "USN: uuid:" + uuid + "::urn:ses-com:device:SatIPServer:1\r\n"
                                 "BOOTID.UPNP.ORG: " + QByteArray::number(bootId) + "\r\n"
                                 "CONFIGID.UPNP.ORG: 0\r\n"
                                 "\r\n";
        m_socket.writeDatagram(reply, d.senderAddress(), quint16(d.senderPort()));
    }
}

FakeHttpServer::FakeHttpServer(QObject *parent) : QObject(parent)
{
    m_server.listen(QHostAddress::LocalHost, 0);
    connect(&m_server, &QTcpServer::newConnection, this, &FakeHttpServer::onConnection);
}

QByteArray FakeHttpServer::baseUrl() const
{
    return "http://127.0.0.1:" + QByteArray::number(port());
}

void FakeHttpServer::setFile(const QByteArray &path, const QByteArray &body, const QByteArray &contentType, int status)
{
    m_files.insert(path, File{body, contentType, status});
}

void FakeHttpServer::setHandler(const QByteArray &pathPrefix, Handler handler)
{
    m_handlers.append({pathPrefix, std::move(handler)});
}

void FakeHttpServer::writeResponse(QTcpSocket *socket, int status, const QByteArray &contentType,
                                   const QByteArray &body, bool close)
{
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK" : " Error") + "\r\n";
    if (!contentType.isEmpty())
        out += "Content-Type: " + contentType + "\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    out += "Connection: close\r\n\r\n";
    out += body;
    socket->write(out);
    if (close)
        socket->disconnectFromHost();
}

void FakeHttpServer::onConnection()
{
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
            buffer->append(socket->readAll());
            if (!buffer->contains("\r\n\r\n"))
                return;
            const QByteArray requestLine = buffer->left(buffer->indexOf("\r\n"));
            const QList<QByteArray> parts = requestLine.split(' ');
            const QByteArray target = parts.value(1);
            const QByteArray path = target.left(target.indexOf('?') < 0 ? target.size() : target.indexOf('?'));
            m_requests[path]++;
            buffer->clear();

            for (const auto &[prefix, handler] : std::as_const(m_handlers)) {
                if (path.startsWith(prefix)) {
                    handler(socket, target);
                    return;
                }
            }
            const auto it = m_files.constFind(path);
            if (it == m_files.cend())
                writeResponse(socket, 404, "text/plain", "not found");
            else
                writeResponse(socket, it->status, it->contentType, it->body);
        });
    }
}

QByteArray makeTsPackets(quint32 firstIndex, int count)
{
    QByteArray out(count * 188, '\xff');
    for (int i = 0; i < count; ++i) {
        char *p = out.data() + i * 188;
        const quint32 index = firstIndex + quint32(i);
        p[0] = 0x47;
        p[1] = 0x01;
        p[2] = 0x00;
        p[3] = char(0x10 | (index & 0x0f));
        qToBigEndian<quint32>(index, p + 4);
    }
    return out;
}

QList<quint32> tsPacketIndexes(const QByteArray &ts, bool *aligned)
{
    QList<quint32> list;
    bool ok = ts.size() % 188 == 0;
    for (qsizetype i = 0; i + 188 <= ts.size(); i += 188) {
        if (ts[i] != 0x47) {
            ok = false;
            continue;
        }
        list.append(qFromBigEndian<quint32>(ts.constData() + i + 4));
    }
    if (aligned)
        *aligned = ok;
    return list;
}

QByteArray makeRtcpSes1(const QByteArray &text)
{
    auto header = [](int count, int type, int lengthWords) {
        QByteArray h(4, '\0');
        h[0] = char(0x80 | count);
        h[1] = char(type);
        qToBigEndian<quint16>(quint16(lengthWords), h.data() + 2);
        return h;
    };
    QByteArray sr = header(0, 200, 6) + QByteArray(24, '\x11');
    QByteArray body = QByteArray("\x00\x00\x00\x01", 4) + "SES1";
    QByteArray idAndLength(4, '\0');
    qToBigEndian<quint16>(quint16(text.size()), idAndLength.data() + 2);
    body += idAndLength + text;
    while (body.size() % 4)
        body += '\0';
    return sr + header(0, 204, int(body.size() / 4)) + body;
}

FakeRtspServer::FakeRtspServer(QObject *parent) : QObject(parent)
{
    m_server.listen(QHostAddress::LocalHost, 0);
    // Any address, so multicast can leave by a real interface.
    m_udp.bind(QHostAddress::AnyIPv4, 0);
    m_udpRtcp.bind(QHostAddress::AnyIPv4, 0);
    connect(&m_server, &QTcpServer::newConnection, this, &FakeRtspServer::onConnection);
    m_dataTimer = new QTimer(this);
    connect(m_dataTimer, &QTimer::timeout, this, &FakeRtspServer::tick);
    m_rtcpTimer = new QTimer(this);
    connect(m_rtcpTimer, &QTimer::timeout, this, [this] {
        // DVB-T2 format: tuner=fe,level,lock,quality,freq,bw,msys,...
        const QByteArray text = rtcpText ? rtcpText(m_query)
                                         : QByteArray("ver=1.1;tuner=1,200,1,15,538.00,8,dvbt2,32k,256qam,1/128,23,0,,0;pids=0,16");
        sendRtcp(makeRtcpSes1(text));
    });
}

int FakeRtspServer::count(const QByteArray &method) const
{
    return int(std::count_if(requests.cbegin(), requests.cend(), [&](const Request &r) { return r.method == method; }));
}

void FakeRtspServer::onConnection()
{
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
            buffer->append(socket->readAll());
            for (;;) {
                const qsizetype end = buffer->indexOf("\r\n\r\n");
                if (end < 0)
                    return;
                const QByteArray request = buffer->left(end);
                buffer->remove(0, end + 4);
                handle(socket, request);
                if (socket->state() != QAbstractSocket::ConnectedState)
                    return;
            }
        });
    }
}

void FakeRtspServer::reply(QTcpSocket *socket, int status, int cseq, const QList<QByteArray> &headers,
                           const QByteArray &body)
{
    QByteArray out = "RTSP/1.0 " + QByteArray::number(status) + (status == 200 ? " OK" : " Error") + "\r\n";
    out += "CSeq: " + QByteArray::number(cseq) + "\r\n";
    for (const QByteArray &h : headers)
        out += h + "\r\n";
    if (!body.isEmpty())
        out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    out += "\r\n" + body;
    socket->write(out);
    if (closeAfterReply)
        socket->disconnectFromHost();
}

void FakeRtspServer::handle(QTcpSocket *socket, const QByteArray &text)
{
    const QList<QByteArray> lines = text.split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    Request r;
    r.method = first.value(0);
    r.uri = first.value(1);
    int cseq = 0;
    for (const QByteArray &rawLine : lines.mid(1)) {
        const QByteArray line = rawLine.trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon < 0)
            continue;
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == "cseq")
            cseq = value.toInt();
        else if (name == "session")
            r.session = value;
        else if (name == "transport")
            r.transport = value;
    }
    requests.append(r);
    if (ignoreRequests)
        return;

    const qsizetype q = r.uri.indexOf('?');
    const QByteArray query = q >= 0 ? r.uri.mid(q + 1) : QByteArray();
    const int timeout = m_mode == Mode::Multicast ? multicastTimeout : sessionTimeout;
    const QByteArray sessionHeader = "Session: " + m_session + (sendTimeout ? ";timeout=" + QByteArray::number(timeout) : QByteArray());

    if (r.method == "SETUP") {
        if (busySetups > 0) {
            --busySetups;
            reply(socket, 503, cseq, {}, "No-More: frontends");
            return;
        }
        if (setupStatus != 200) {
            reply(socket, setupStatus, cseq, {}, setupErrorBody);
            return;
        }
        QByteArray destination;
        quint16 requestedPort = 0;
        for (const QByteArray &part : r.transport.split(';')) {
            if (part.startsWith("client_port="))
                m_clientPort = quint16(part.mid(12).split('-').value(0).toUInt());
            else if (part.startsWith("destination="))
                destination = part.mid(12);
            else if (part.startsWith("port="))
                requestedPort = quint16(part.mid(5).split('-').value(0).toUInt());
        }
        m_session = QByteArray::number(0x1234 + count("SETUP"), 16).rightJustified(10, '0');
        m_query = query;
        m_streamId = 7;
        QByteArray transport;
        int setupTimeout = sessionTimeout;
        if (r.transport.startsWith("RTP/AVP/TCP") && offerTcp) {
            m_mode = Mode::Tcp;
            m_tcp = socket;
            transport = "Transport: RTP/AVP/TCP;interleaved=0-1";
        } else if (r.transport.contains(";multicast")) {
            m_mode = Mode::Multicast;
            if (destination.isEmpty() && pickMulticastGroup)
                destination = "239.255.42.42";
            if (requestedPort == 0 && pickMulticastGroup)
                requestedPort = 47000;
            if (destination.isEmpty())
                destination = "0.0.0.0";
            m_client = QHostAddress(QString::fromLatin1(destination));
            m_clientPort = requestedPort;
            m_udp.setMulticastInterface(multicastInterface);
            m_udpRtcp.setMulticastInterface(multicastInterface);
            // TTL 0: delivered on this machine only, nothing goes onto the LAN.
            m_udp.setSocketOption(QAbstractSocket::MulticastTtlOption, 0);
            m_udpRtcp.setSocketOption(QAbstractSocket::MulticastTtlOption, 0);
            transport = "Transport: RTP/AVP;multicast;destination=" + destination + ";port="
                + QByteArray::number(requestedPort) + "-" + QByteArray::number(requestedPort ? requestedPort + 1 : 0)
                + ";ttl=1";
            setupTimeout = multicastTimeout;
        } else {
            m_mode = Mode::Unicast;
            m_client = socket->peerAddress();
            if (r.transport.startsWith("RTP/AVP/TCP"))
                m_clientPort = 0; // what SatPI does
            transport = "Transport: RTP/AVP;unicast;destination=" + m_client.toString().toLatin1()
                + ";source=127.0.0.1;client_port=" + QByteArray::number(m_clientPort) + "-"
                + QByteArray::number(m_clientPort ? m_clientPort + 1 : 0) + ";server_port="
                + QByteArray::number(m_udp.localPort()) + "-" + QByteArray::number(m_udpRtcp.localPort());
        }
        reply(socket, 200, cseq,
              {"Session: " + m_session + (sendTimeout ? ";timeout=" + QByteArray::number(setupTimeout) : QByteArray()),
               transport, "com.ses.streamID: " + QByteArray::number(m_streamId)});
        return;
    }
    if (r.session != m_session || m_session.isEmpty()) {
        if (r.method == "OPTIONS" && r.session.isEmpty()) {
            reply(socket, 200, cseq, {"Public: OPTIONS, SETUP, PLAY, TEARDOWN, DESCRIBE"});
            return;
        }
        reply(socket, 454, cseq);
        return;
    }
    if (r.method == "PLAY") {
        if (!query.isEmpty()) {
            if (playStatus != 200) {
                reply(socket, playStatus, cseq);
                return;
            }
            m_query = query;
        }
        reply(socket, 200, cseq, {sessionHeader, "RTP-Info: url=rtsp://127.0.0.1/stream=7;seq=" + QByteArray::number(m_seq)});
        startData();
        return;
    }
    if (r.method == "OPTIONS") {
        if (answerOptionsWith454) {
            m_session.clear();
            stopData();
            reply(socket, 454, cseq);
            return;
        }
        reply(socket, 200, cseq, {sessionHeader, "Public: OPTIONS, SETUP, PLAY, TEARDOWN, DESCRIBE"});
        return;
    }
    if (r.method == "TEARDOWN") {
        stopData();
        m_session.clear();
        if (teardownDelayMs > 0)
            QTimer::singleShot(teardownDelayMs, socket, [this, socket, cseq] { reply(socket, 200, cseq); });
        else
            reply(socket, 200, cseq);
        return;
    }
    reply(socket, 405, cseq);
}

void FakeRtspServer::startData()
{
    if (m_playing)
        return;
    m_playing = true;
    m_dataTimer->start(dataIntervalMs);
    m_rtcpTimer->start(rtcpIntervalMs);
}

void FakeRtspServer::stopData()
{
    m_playing = false;
    m_dataTimer->stop();
    m_rtcpTimer->stop();
}

void FakeRtspServer::sendRtp(const QByteArray &payload, quint16 seq)
{
    QByteArray packet(12, '\0');
    packet[0] = '\x80';
    packet[1] = 33;
    qToBigEndian<quint16>(seq, packet.data() + 2);
    qToBigEndian<quint32>(m_rtpCount * 900, packet.data() + 4);
    qToBigEndian<quint32>(0xdeadbeef, packet.data() + 8);
    packet += payload;
    if (m_mode == Mode::Tcp) {
        if (!m_tcp)
            return;
        QByteArray frame("$\0\0\0", 4);
        qToBigEndian<quint16>(quint16(packet.size()), frame.data() + 2);
        m_tcp->write(frame + packet);
        return;
    }
    if (m_udp.writeDatagram(packet, m_client, m_clientPort) < 0) {
        ++sendFailures;
    }
}

void FakeRtspServer::sendRtcp(const QByteArray &packet)
{
    if (m_mode == Mode::Tcp) {
        if (!m_tcp)
            return;
        QByteArray frame("$\1\0\0", 4);
        qToBigEndian<quint16>(quint16(packet.size()), frame.data() + 2);
        m_tcp->write(frame + packet);
        return;
    }
    m_udpRtcp.writeDatagram(packet, m_client, quint16(m_clientPort + 1));
}

void FakeRtspServer::tick()
{
    if (!sendData)
        return;
    for (int i = 0; i < packetsPerTick; ++i) {
        ++m_rtpCount;
        const quint16 seq = m_seq++;
        QByteArray payload;
        if (emptyEvery && m_rtpCount % emptyEvery == 0) {
            // no payload
        } else {
            payload = tsSource ? tsSource(m_query, tsPerRtp) : makeTsPackets(m_tsIndex, tsPerRtp);
            m_tsIndex += quint32(tsPerRtp);
        }
        if (dropEvery && m_rtpCount % dropEvery == 0)
            continue;
        if (swapEvery && m_rtpCount % swapEvery == 0) {
            m_held = payload;
            m_heldSeq = seq;
            m_hasHeld = true;
            continue;
        }
        sendRtp(payload, seq);
        if (duplicateEvery && m_rtpCount % duplicateEvery == 0)
            sendRtp(payload, seq);
        if (m_hasHeld) {
            sendRtp(m_held, m_heldSeq);
            m_hasHeld = false;
        }
    }
}
