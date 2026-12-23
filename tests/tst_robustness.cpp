// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
// Feeds truncated and damaged copies of the fixtures to every parser. The
// checks are that nothing crashes and, under ASan/UBSan, that nothing reads
// out of bounds.
#include "testutil.h"

#include <satip/m3u.h>
#include <satip/rtsp.h>
#include <satip/serverdescription.h>
#include <satip/signalstatus.h>
#include <satip/ssdp.h>
#include <satip/tunerequest.h>

#include <QDirIterator>
#include <QRandomGenerator>

using namespace satip;

namespace {

void feedAll(const QByteArray &data)
{
    parseSsdpMessage(data);
    parseServerDescription(data, QUrl(QStringLiteral("http://192.0.2.1/desc.xml")));
    parseM3u(data, QUrl(QStringLiteral("http://192.0.2.1/")));
    findSes1String(data);
    parseRtcpSignalStatus(data);
    SdpDescription::parse(data);
    const QString text = QString::fromLatin1(data);
    SignalStatus::fromFmtp(text);
    TuneRequest::fromQuery(text);
    Transport::parse(data);
    SessionHeader::parse(data);
    parseErrorParameters(data);

    RtspResponseParser parser;
    parser.append(data);
    for (int i = 0; i < 100; ++i) {
        const auto r = parser.next();
        if (r == RtspResponseParser::Result::NeedMore)
            break;
        if (r == RtspResponseParser::Result::Response) {
            const RtspResponse resp = parser.takeResponse();
            resp.cseq();
            resp.session();
            resp.transport();
            resp.error();
        }
    }
}

}

class TestRobustness : public QObject
{
    Q_OBJECT

private slots:
    void damagedFixtures()
    {
        QList<QByteArray> inputs;
        QDirIterator it(QStringLiteral(SATIP_TEST_DATA), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
            inputs.append(readTestFile(QDir(QStringLiteral(SATIP_TEST_DATA)).relativeFilePath(it.next())));
        QVERIFY(inputs.size() > 20);

        QRandomGenerator rng(42);
        for (const QByteArray &input : std::as_const(inputs)) {
            const qsizetype step = qMax<qsizetype>(1, input.size() / 64);
            for (qsizetype n = 0; n <= input.size(); n += step)
                feedAll(input.left(n));
            for (int round = 0; round < 50; ++round) {
                QByteArray damaged = input;
                const int flips = 1 + int(rng.bounded(8));
                for (int i = 0; i < flips && !damaged.isEmpty(); ++i)
                    damaged[rng.bounded(int(damaged.size()))] = char(rng.bounded(256));
                feedAll(damaged);
            }
        }
    }

    void randomBytes()
    {
        QRandomGenerator rng(7);
        for (int round = 0; round < 500; ++round) {
            QByteArray data(int(rng.bounded(300)), '\0');
            for (char &c : data)
                c = char(rng.bounded(256));
            // Make some of them look like RTCP or RTSP so the parsers go deeper.
            if (round % 3 == 0 && data.size() > 1)
                data[0] = '\x80';
            if (round % 3 == 1)
                data.prepend("RTSP/1.0 200 OK\r\nContent-Length: 5\r\n\r\n");
            feedAll(data);
        }
    }
};

QTEST_GUILESS_MAIN(TestRobustness)
#include "tst_robustness.moc"
