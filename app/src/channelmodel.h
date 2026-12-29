// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "channelstore.h"

class EpgStore;
class LogoProvider;

#include <QAbstractListModel>

// The channels of one server as rows of a view: all channels, TV, radio or a
// favourites list, filtered by name. Channel indexes refer to the store.
class ChannelModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int view READ view WRITE setView NOTIFY viewChanged)
    Q_PROPERTY(bool hdOnly READ hdOnly WRITE setHdOnly NOTIFY filterChanged)
    Q_PROPERTY(int access READ access WRITE setAccess NOTIFY filterChanged)
    Q_PROPERTY(QStringList viewNames READ viewNames NOTIFY viewNamesChanged)
    Q_PROPERTY(QStringList favouriteNames READ favouriteNames NOTIFY viewNamesChanged)
    Q_PROPERTY(bool editing READ editing WRITE setEditing NOTIFY editingChanged)
    Q_PROPERTY(bool canReorder READ canReorder NOTIFY reorderChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)
    Q_PROPERTY(QString source READ source NOTIFY countChanged)

public:
    enum Role {
        NumberRole = Qt::UserRole + 1,
        NameRole,
        InitialsRole,
        ChannelIndexRole,
        PlayableRole,
        HiddenRole,
        RadioRole,
        HdRole,
        ScrambledRole,
        FavouriteRole,
        RenamedRole,
        OriginalNameRole,
        NowTitleRole,
        NowProgressRole,
        NextTitleRole,
        LogoRole
    };
    // Views before the favourites lists.
    enum View { AllView, TvView, RadioView, FirstFavouriteView };
    enum Access { AnyAccess, FreeOnly, ScrambledOnly };
    Q_ENUM(Access)

    explicit ChannelModel(ChannelStore *store, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // After the store was replaced or loaded.
    void reset();
    // After one channel of the store changed.
    void channelChanged(int channelIndex) { emitRowChanged(channelIndex); }
    void setEpg(EpgStore *epg);
    void setLogos(LogoProvider *logos);
    int indexOfServiceRef(const QString &ref) const;

    int totalCount() const { return int(m_store->channels.size()); }
    const Channel *channel(int channelIndex) const;
    // Position among the channels that are not hidden, from 1; 0 for hidden ones.
    int number(int channelIndex) const;
    int indexOfKey(const QString &key) const { return m_store->indexOf(key); }
    // The next channel of the current view (hidden and filtered ones skipped).
    int neighbour(int channelIndex, int delta) const;
    QString source() const;
    // The channels of the current view without hidden ones, ignoring the search.
    QList<int> exportChannels() const;
    // The playable channels with text in their name, whatever the view.
    QList<int> search(const QString &text) const;
    QVariant channelData(int channelIndex, int role) const;

    Q_INVOKABLE int rowOfChannel(int channelIndex) const;
    Q_INVOKABLE int channelOfRow(int row) const;

    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    bool hdOnly() const { return m_hdOnly; }
    void setHdOnly(bool on);
    int access() const { return m_access; }
    void setAccess(int access);
    int view() const { return m_view; }
    void setView(int view);
    QStringList viewNames() const;
    QStringList favouriteNames() const;
    bool editing() const { return m_editing; }
    void setEditing(bool editing);
    bool canReorder() const;

    // Editing; each change is saved by the controller.
    Q_INVOKABLE void moveRow(int from, int to);
    Q_INVOKABLE void rename(int channelIndex, const QString &name);
    Q_INVOKABLE void setHidden(int channelIndex, bool hidden);
    Q_INVOKABLE void removeChannel(int channelIndex);
    // path in the collection, "none", or empty for automatic.
    Q_INVOKABLE void setLogo(int channelIndex, const QString &path);
    Q_INVOKABLE QString logoChoice(int channelIndex) const;
    Q_INVOKABLE QVariantList logoCandidates(int channelIndex) const;
    Q_INVOKABLE void sortByName();
    Q_INVOKABLE void sortByNumber();
    Q_INVOKABLE bool isFavourite(int channelIndex, int list) const;
    Q_INVOKABLE void setFavourite(int channelIndex, int list, bool favourite);
    // Returns the view of the new list.
    Q_INVOKABLE int addFavouriteList(const QString &name);
    Q_INVOKABLE void renameFavouriteList(int list, const QString &name);
    Q_INVOKABLE void removeFavouriteList(int list);

    Q_INVOKABLE static QString initials(const QString &name);

signals:
    void filterChanged();
    void viewChanged();
    void reorderChanged();
    void viewNamesChanged();
    void editingChanged();
    void countChanged();
    // The user changed the order of all channels.
    void sorted();
    // The store changed and should be saved.
    void changed();

private:
    QList<int> viewChannels(bool applyFilter) const;
    void rebuild();
    void updateNumbers();
    void emitRowChanged(int channelIndex);
    FavouriteList *favouriteList(int view);

    ChannelStore *m_store;
    EpgStore *m_epg = nullptr;
    LogoProvider *m_logos = nullptr;
    QList<int> m_rows;
    QList<int> m_numbers;
    QString m_filter;
    int m_view = AllView;
    bool m_hdOnly = false;
    int m_access = AnyAccess;
    bool m_editing = false;
};
