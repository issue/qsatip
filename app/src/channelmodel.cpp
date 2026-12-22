// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelmodel.h"

using namespace satip;

ChannelModel::ChannelModel(QObject *parent) : QAbstractListModel(parent) {}

int ChannelModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_visible.size());
}

QVariant ChannelModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_visible.size())
        return {};
    const int channel = m_visible[index.row()];
    const M3uEntry &e = m_entries[channel];
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return e.name;
    case NumberRole:
        return number(channel);
    case InitialsRole:
        return initials(e.name);
    case ChannelIndexRole:
        return channel;
    case PlayableRole:
        return e.type != M3uEntry::Type::Other;
    }
    return {};
}

QHash<int, QByteArray> ChannelModel::roleNames() const
{
    return {{NumberRole, "number"},
            {NameRole, "name"},
            {InitialsRole, "initials"},
            {ChannelIndexRole, "channelIndex"},
            {PlayableRole, "playable"}};
}

void ChannelModel::setEntries(const QList<M3uEntry> &entries)
{
    beginResetModel();
    m_entries = entries;
    m_visible.clear();
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_filter.isEmpty() || m_entries[i].name.contains(m_filter, Qt::CaseInsensitive))
            m_visible.append(i);
    }
    endResetModel();
    emit countChanged();
}

const M3uEntry *ChannelModel::entry(int channelIndex) const
{
    return channelIndex >= 0 && channelIndex < m_entries.size() ? &m_entries[channelIndex] : nullptr;
}

int ChannelModel::number(int channelIndex) const
{
    const M3uEntry *e = entry(channelIndex);
    return e && e->lcn ? *e->lcn : channelIndex + 1;
}

int ChannelModel::indexOfName(const QString &name) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].name == name)
            return i;
    }
    return -1;
}

int ChannelModel::rowOfChannel(int channelIndex) const
{
    return int(m_visible.indexOf(channelIndex));
}

int ChannelModel::channelOfRow(int row) const
{
    return row >= 0 && row < m_visible.size() ? m_visible[row] : -1;
}

void ChannelModel::setFilter(const QString &filter)
{
    if (filter == m_filter)
        return;
    m_filter = filter;
    setEntries(m_entries);
    emit filterChanged();
}

QString ChannelModel::initials(const QString &name)
{
    QString out;
    for (const QString &word : name.split(u' ', Qt::SkipEmptyParts)) {
        const QChar c = word.at(0);
        if (c.isLetterOrNumber())
            out += c.toUpper();
        if (out.size() == 2)
            break;
    }
    return out.isEmpty() ? name.left(2).toUpper() : out;
}
