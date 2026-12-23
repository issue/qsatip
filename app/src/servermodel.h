// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/discovery.h>

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

// The servers Discovery knows, sorted by name.
class ServerModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by TvController")
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Role { NameRole = Qt::UserRole + 1, HostRole, UuidRole, TunersRole, ManualRole };

    explicit ServerModel(satip::Discovery *discovery, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const satip::ServerInfo *server(int row) const;
    int indexOf(const QString &uuid) const;

signals:
    void countChanged();

private:
    void reload();

    satip::Discovery *m_discovery;
    QList<satip::ServerInfo> m_servers;
};
