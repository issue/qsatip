// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/error.h>

#include <QByteArray>

namespace satip {

ErrorParameters parseErrorParameters(QByteArrayView body)
{
    ErrorParameters p;
    for (const QByteArray &raw : QByteArray(body.data(), body.size()).split('\n')) {
        const QByteArray line = raw.trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QString value = QString::fromUtf8(line.mid(colon + 1).trimmed());
        if (name == "check-syntax")
            p.checkSyntax = value;
        else if (name == "out-of-range")
            p.outOfRange = value.split(u' ', Qt::SkipEmptyParts);
        else if (name == "no-more")
            p.noMore = value.split(u' ', Qt::SkipEmptyParts);
    }
    return p;
}

Error Error::fromStatus(int status, const QString &reason, QByteArrayView body)
{
    Error e;
    if (status >= 200 && status < 300)
        return e;

    e.status = status;
    e.message = QStringLiteral("%1 %2").arg(status).arg(reason);
    e.parameters = parseErrorParameters(body);

    switch (status) {
    case 400:
        e.kind = Kind::BadRequest;
        break;
    case 403:
        e.kind = Kind::Forbidden;
        break;
    case 404:
        e.kind = Kind::NotFound;
        break;
    case 453:
        e.kind = Kind::NotEnoughBandwidth;
        break;
    case 454:
        e.kind = Kind::SessionNotFound;
        break;
    case 503:
        e.kind = Kind::ServiceUnavailable;
        break;
    default:
        e.kind = Kind::Status;
        break;
    }
    return e;
}

}
