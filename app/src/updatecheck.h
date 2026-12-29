// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

class QNetworkAccessManager;

// Asks GitHub for the newest release, once a day if the user wants it.
class UpdateCheck : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int choice READ choice WRITE setChoice NOTIFY changed)
    // Empty when this is the newest one, as far as known.
    Q_PROPERTY(QString newVersion READ newVersion NOTIFY changed)
    Q_PROPERTY(bool announce READ announce NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    // The result of check(), for the settings.
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QUrl page READ page CONSTANT)

public:
    enum Choice { NotAsked, Yes, No };
    Q_ENUM(Choice)

    explicit UpdateCheck(QObject *parent = nullptr);
    UpdateCheck(const QUrl &api, QObject *parent);

    int choice() const { return m_choice; }
    void setChoice(int choice);
    QString newVersion() const;
    bool announce() const;
    bool checking() const { return m_checking; }
    QString status() const { return m_status; }
    QUrl page() const;

    Q_INVOKABLE void check();
    // Not again for this version.
    Q_INVOKABLE void dismiss();
    void checkIfDue();

signals:
    void changed();

private:
    void fetch();

    QUrl m_api;
    QNetworkAccessManager *m_nam;
    QTimer m_timer;
    int m_choice = NotAsked;
    QString m_latest;
    QString m_dismissed;
    QString m_status;
    bool m_checking = false;
    bool m_byHand = false;
};
