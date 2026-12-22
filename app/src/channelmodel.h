// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <satip/m3u.h>

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

// The channels of one server, from its M3U list. Rows are filtered by name;
// channel indexes refer to the whole list.
class ChannelModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by TvController")
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)

public:
    enum Role { NumberRole = Qt::UserRole + 1, NameRole, InitialsRole, ChannelIndexRole, PlayableRole };

    explicit ChannelModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setEntries(const QList<satip::M3uEntry> &entries);
    int totalCount() const { return int(m_entries.size()); }
    const satip::M3uEntry *entry(int channelIndex) const;
    int number(int channelIndex) const;
    int indexOfName(const QString &name) const;

    Q_INVOKABLE int rowOfChannel(int channelIndex) const;
    Q_INVOKABLE int channelOfRow(int row) const;

    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);

    static QString initials(const QString &name);

signals:
    void filterChanged();
    void countChanged();

private:

    QList<satip::M3uEntry> m_entries;
    QList<int> m_visible;
    QString m_filter;
};
