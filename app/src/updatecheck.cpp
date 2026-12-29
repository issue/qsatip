// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "updatecheck.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QVersionNumber>

using namespace Qt::StringLiterals;

UpdateCheck::UpdateCheck(QObject *parent)
    : UpdateCheck(QUrl(u"https://api.github.com/repos/issue/qsatip/releases/latest"_s), parent)
{
}

UpdateCheck::UpdateCheck(const QUrl &api, QObject *parent)
    : QObject(parent), m_api(api), m_nam(new QNetworkAccessManager(this))
{
    const QSettings settings;
    m_choice = qBound(0, settings.value(u"updates/choice"_s, int(NotAsked)).toInt(), 2);
    m_latest = settings.value(u"updates/latest"_s).toString();
    m_dismissed = settings.value(u"updates/dismissed"_s).toString();
    connect(&m_timer, &QTimer::timeout, this, &UpdateCheck::checkIfDue);
    m_timer.start(3600 * 1000);
    QTimer::singleShot(5000, this, &UpdateCheck::checkIfDue);
}

QUrl UpdateCheck::page() const
{
    return QUrl(u"https://github.com/issue/qsatip/releases/latest"_s);
}

void UpdateCheck::setChoice(int choice)
{
    choice = qBound(0, choice, 2);
    if (choice == m_choice)
        return;
    m_choice = choice;
    QSettings().setValue(u"updates/choice"_s, choice);
    emit changed();
    checkIfDue();
}

QString UpdateCheck::newVersion() const
{
    const auto own = QVersionNumber::fromString(QCoreApplication::applicationVersion());
    return QVersionNumber::fromString(m_latest) > own ? m_latest : QString();
}

bool UpdateCheck::announce() const
{
    const QString version = newVersion();
    return m_choice == Yes && !version.isEmpty() && version != m_dismissed;
}

void UpdateCheck::dismiss()
{
    m_dismissed = newVersion();
    QSettings().setValue(u"updates/dismissed"_s, m_dismissed);
    emit changed();
}

void UpdateCheck::checkIfDue()
{
    const auto last = QSettings().value(u"updates/checked"_s).toDateTime();
    const auto now = QDateTime::currentDateTimeUtc();
    if (m_choice == Yes && (!last.isValid() || last > now || last.secsTo(now) >= 24 * 3600))
        fetch();
}

void UpdateCheck::check()
{
    m_byHand = true;
    m_status = tr("Checking…");
    emit changed();
    fetch();
}

void UpdateCheck::fetch()
{
    if (m_checking)
        return;
    m_checking = true;
    emit changed();
    QNetworkRequest request(m_api);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"qsatip"_s);
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_nam->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_checking = false;
        QString tag = QJsonDocument::fromJson(reply->readAll()).object().value(u"tag_name"_s).toString();
        if (tag.startsWith(u'v'))
            tag.remove(0, 1);
        const auto version = QVersionNumber::fromString(tag);
        const bool ok = reply->error() == QNetworkReply::NoError && !version.isNull();
        if (ok) {
            m_latest = version.toString();
            QSettings settings;
            settings.setValue(u"updates/latest"_s, m_latest);
            settings.setValue(u"updates/checked"_s, QDateTime::currentDateTimeUtc());
        }
        if (m_byHand) {
            m_status = !ok                    ? tr("Could not check for a new version.")
                     : newVersion().isEmpty() ? tr("You have the newest version.")
                                              : tr("QSatIP %1 is out.").arg(newVersion());
        }
        m_byHand = false;
        emit changed();
    });
}
