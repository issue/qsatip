// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QTcpServer>
#include <QUdpSocket>

#include <functional>

class QTcpSocket;

// Answers M-SEARCH on a unicast port on 127.0.0.1.
class FakeSsdpResponder : public QObject
{
    Q_OBJECT

public:
    explicit FakeSsdpResponder(QObject *parent = nullptr);

    quint16 port() const { return m_socket.localPort(); }
    int searchesReceived() const { return m_searches; }

    QByteArray uuid = "53617450-495f-5365-7276-000000000001";
    QByteArray location;
    int bootId = 1;
    int maxAge = 1800;
    bool answer = true;

private:
    void read();

    QUdpSocket m_socket;
    int m_searches = 0;
};

// A tiny HTTP/1.0 server. Static files by path; a handler can take over a
// path prefix and write to the socket itself (for streaming).
class FakeHttpServer : public QObject
{
    Q_OBJECT

public:
    using Handler = std::function<void(QTcpSocket *socket, const QByteArray &target)>;

    explicit FakeHttpServer(QObject *parent = nullptr);

    quint16 port() const { return m_server.serverPort(); }
    QByteArray baseUrl() const;

    void setFile(const QByteArray &path, const QByteArray &body, const QByteArray &contentType = "text/xml",
                 int status = 200);
    void setHandler(const QByteArray &pathPrefix, Handler handler);
    int requests(const QByteArray &path) const { return m_requests.value(path); }

    static void writeResponse(QTcpSocket *socket, int status, const QByteArray &contentType,
                              const QByteArray &body, bool close = true);

private:
    struct File
    {
        QByteArray body;
        QByteArray contentType;
        int status = 200;
    };

    void onConnection();

    QTcpServer m_server;
    QHash<QByteArray, File> m_files;
    QList<QPair<QByteArray, Handler>> m_handlers;
    QHash<QByteArray, int> m_requests;
};
