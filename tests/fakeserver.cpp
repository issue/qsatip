// SPDX-License-Identifier: GPL-3.0-or-later
#include "fakeserver.h"

#include <QNetworkDatagram>
#include <QTcpSocket>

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
