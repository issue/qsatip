// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "servermodel.h"

using namespace satip;

ServerModel::ServerModel(Discovery *discovery, QObject *parent) : QAbstractListModel(parent), m_discovery(discovery)
{
    connect(discovery, &Discovery::serverAdded, this, &ServerModel::reload);
    connect(discovery, &Discovery::serverRemoved, this, &ServerModel::reload);
    connect(discovery, &Discovery::serverChanged, this, [this](const ServerInfo &info) {
        const int row = indexOf(info.uuid);
        if (row < 0) {
            reload();
            return;
        }
        m_servers[row] = info;
        emit dataChanged(index(row), index(row));
    });
}

void ServerModel::reload()
{
    beginResetModel();
    m_servers = m_discovery->servers();
    endResetModel();
    emit countChanged();
}

int ServerModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_servers.size());
}

QVariant ServerModel::data(const QModelIndex &index, int role) const
{
    const ServerInfo *s = server(index.row());
    if (!s)
        return {};
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return s->displayName();
    case HostRole:
        return s->host();
    case UuidRole:
        return s->uuid;
    case TunersRole: {
        QStringList parts;
        for (const Capability &c : s->description.capabilities)
            parts.append(QStringLiteral("%1× %2").arg(c.frontends).arg(toQueryValue(c.system).toUpper()));
        return parts.join(QStringLiteral(", "));
    }
    case ManualRole:
        return s->manual;
    }
    return {};
}

QHash<int, QByteArray> ServerModel::roleNames() const
{
    return {{NameRole, "name"}, {HostRole, "host"}, {UuidRole, "uuid"}, {TunersRole, "tuners"}, {ManualRole, "manual"}};
}

const ServerInfo *ServerModel::server(int row) const
{
    return row >= 0 && row < m_servers.size() ? &m_servers[row] : nullptr;
}

int ServerModel::indexOf(const QString &uuid) const
{
    for (int i = 0; i < m_servers.size(); ++i) {
        if (m_servers[i].uuid == uuid)
            return i;
    }
    return -1;
}
