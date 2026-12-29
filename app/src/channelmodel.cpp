// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelmodel.h"
#include "logos.h"

#include "epgstore.h"

ChannelModel::ChannelModel(ChannelStore *store, QObject *parent) : QAbstractListModel(parent), m_store(store) {}

int ChannelModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant ChannelModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_rows.size())
        return {};
    return channelData(m_rows[index.row()], role);
}

QVariant ChannelModel::channelData(int i, int role) const
{
    const Channel &c = m_store->channels[i];
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return c.name;
    case NumberRole:
        return number(i);
    case InitialsRole:
        return initials(c.name);
    case LogoRole:
        return m_logos ? m_logos->logoFor(c) : QString();
    case ChannelIndexRole:
        return i;
    case PlayableRole:
        return c.kind != Channel::Kind::Other;
    case HiddenRole:
        return c.hidden;
    case RadioRole:
        return c.kind == Channel::Kind::Radio;
    case HdRole:
        return c.hd;
    case ScrambledRole:
        return c.scrambled;
    case FavouriteRole:
        for (const FavouriteList &f : std::as_const(m_store->favourites)) {
            if (f.keys.contains(c.key))
                return true;
        }
        return false;
    case RenamedRole:
        return c.renamed();
    case OriginalNameRole:
        return c.originalName;
    case NowTitleRole:
    case NowProgressRole:
    case NextTitleRole: {
        if (!m_epg || c.serviceRef.isEmpty())
            return role == NowProgressRole ? QVariant(-1.0) : QVariant(QString());
        const EpgStore::NowNext nn = m_epg->nowNext(c.serviceRef);
        if (role == NowTitleRole)
            return nn.now.title;
        if (role == NextTitleRole)
            return nn.next.title;
        if (!nn.now.isValid() || nn.now.duration <= 0)
            return -1.0;
        const qint64 elapsed = nn.now.start.secsTo(QDateTime::currentDateTimeUtc());
        return qBound(0.0, double(elapsed) / nn.now.duration, 1.0);
    }
    }
    return {};
}

QHash<int, QByteArray> ChannelModel::roleNames() const
{
    return {{NumberRole, "number"},
            {NameRole, "name"},
            {InitialsRole, "initials"},
            {ChannelIndexRole, "channelIndex"},
            {PlayableRole, "playable"},
            {HiddenRole, "hidden"},
            {RadioRole, "radio"},
            {HdRole, "hd"},
            {ScrambledRole, "scrambled"},
            {FavouriteRole, "favourite"},
            {RenamedRole, "renamed"},
            {OriginalNameRole, "originalName"},
            {NowTitleRole, "nowTitle"},
            {NowProgressRole, "nowProgress"},
            {NextTitleRole, "nextTitle"},
            {LogoRole, "logo"}};
}

void ChannelModel::reset()
{
    if (m_view >= FirstFavouriteView + m_store->favourites.size()) {
        m_view = AllView;
        emit viewChanged();
    }
    emit viewNamesChanged();
    rebuild();
}

void ChannelModel::setEpg(EpgStore *epg)
{
    m_epg = epg;
    connect(epg, &EpgStore::changed, this, [this] {
        if (!m_rows.isEmpty())
            emit dataChanged(index(0), index(int(m_rows.size()) - 1), {NowTitleRole, NowProgressRole, NextTitleRole});
    });
}

void ChannelModel::setLogos(LogoProvider *logos)
{
    m_logos = logos;
    connect(logos, &LogoProvider::logosChanged, this, [this] {
        if (!m_rows.isEmpty())
            emit dataChanged(index(0), index(int(m_rows.size()) - 1), {LogoRole});
    });
}

void ChannelModel::setLogo(int channelIndex, const QString &path)
{
    if (channelIndex < 0 || channelIndex >= m_store->channels.size())
        return;
    m_store->channels[channelIndex].logo = path;
    emitRowChanged(channelIndex);
    emit changed();
}

QString ChannelModel::logoChoice(int channelIndex) const
{
    const Channel *c = channel(channelIndex);
    return c ? c->logo : QString();
}

QVariantList ChannelModel::logoCandidates(int channelIndex) const
{
    const Channel *c = channel(channelIndex);
    return c && m_logos ? m_logos->candidatesFor(*c) : QVariantList();
}

int ChannelModel::indexOfServiceRef(const QString &ref) const
{
    for (int i = 0; i < m_store->channels.size(); ++i) {
        if (m_store->channels[i].serviceRef == ref)
            return i;
    }
    return -1;
}

const Channel *ChannelModel::channel(int channelIndex) const
{
    return channelIndex >= 0 && channelIndex < m_store->channels.size() ? &m_store->channels[channelIndex] : nullptr;
}

int ChannelModel::number(int channelIndex) const
{
    return channelIndex >= 0 && channelIndex < m_numbers.size() ? m_numbers[channelIndex] : 0;
}

QString ChannelModel::source() const
{
    switch (m_store->source) {
    case ChannelStore::Source::Scan: return QStringLiteral("scan");
    case ChannelStore::Source::M3u: return QStringLiteral("m3u");
    case ChannelStore::Source::None: break;
    }
    return {};
}

QList<int> ChannelModel::viewChannels(bool applyFilter) const
{
    QList<int> list;
    auto wanted = [&](int i) {
        const Channel &c = m_store->channels[i];
        if (c.hidden && !m_editing)
            return false;
        if (m_view == TvView && c.kind != Channel::Kind::Tv)
            return false;
        if (m_view == RadioView && c.kind != Channel::Kind::Radio)
            return false;
        if (m_hdOnly && !c.hd)
            return false;
        if ((m_access == FreeOnly && c.scrambled) || (m_access == ScrambledOnly && !c.scrambled))
            return false;
        return !applyFilter || m_filter.isEmpty() || c.name.contains(m_filter, Qt::CaseInsensitive);
    };
    if (m_view >= FirstFavouriteView) {
        const int f = m_view - FirstFavouriteView;
        if (f < m_store->favourites.size()) {
            for (const QString &key : std::as_const(m_store->favourites[f].keys)) {
                const int i = m_store->indexOf(key);
                if (i >= 0 && wanted(i))
                    list << i;
            }
        }
        return list;
    }
    for (int i = 0; i < m_store->channels.size(); ++i) {
        if (wanted(i))
            list << i;
    }
    return list;
}

void ChannelModel::setHdOnly(bool on)
{
    if (m_hdOnly == on)
        return;
    m_hdOnly = on;
    rebuild();
    emit filterChanged();
}

void ChannelModel::setAccess(int access)
{
    if (m_access == access)
        return;
    m_access = access;
    rebuild();
    emit filterChanged();
}

void ChannelModel::rebuild()
{
    if (m_logos) {
        QStringList names;
        names.reserve(m_store->channels.size());
        for (const Channel &c : std::as_const(m_store->channels))
            names << c.originalName;
        m_logos->setChannelNames(names);
    }
    emit reorderChanged();
    updateNumbers();
    beginResetModel();
    m_rows = viewChannels(true);
    endResetModel();
    emit countChanged();
}

void ChannelModel::updateNumbers()
{
    m_numbers = QList<int>(m_store->channels.size(), 0);
    int n = 0;
    for (int i = 0; i < m_store->channels.size(); ++i) {
        if (!m_store->channels[i].hidden)
            m_numbers[i] = ++n;
    }
}

QList<int> ChannelModel::exportChannels() const
{
    QList<int> list = viewChannels(false);
    list.removeIf([this](int i) { return m_store->channels[i].hidden; });
    return list;
}

QList<int> ChannelModel::search(const QString &text) const
{
    QList<int> list;
    for (int i = 0; i < m_store->channels.size(); ++i) {
        const Channel &c = m_store->channels[i];
        if (!c.hidden && c.kind != Channel::Kind::Other && c.name.contains(text, Qt::CaseInsensitive))
            list << i;
    }
    return list;
}

int ChannelModel::neighbour(int channelIndex, int delta) const
{
    // Zapping never lands on hidden channels, also while editing.
    QList<int> list = viewChannels(false);
    list.removeIf([this](int i) { return m_store->channels[i].hidden || m_store->channels[i].kind == Channel::Kind::Other; });
    if (list.isEmpty())
        return -1;
    const int pos = int(list.indexOf(channelIndex));
    if (pos < 0)
        return list.first();
    const int n = int(list.size());
    return list[((pos + delta) % n + n) % n];
}

int ChannelModel::rowOfChannel(int channelIndex) const
{
    return int(m_rows.indexOf(channelIndex));
}

int ChannelModel::channelOfRow(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows[row] : -1;
}

void ChannelModel::setFilter(const QString &filter)
{
    if (filter == m_filter)
        return;
    m_filter = filter;
    rebuild();
    emit filterChanged();
    emit viewChanged(); // canReorder
}

void ChannelModel::setView(int view)
{
    if (view < 0 || view >= FirstFavouriteView + m_store->favourites.size() || view == m_view)
        return;
    m_view = view;
    rebuild();
    emit viewChanged();
}

QStringList ChannelModel::viewNames() const
{
    QStringList names{tr("All channels"), tr("TV"), tr("Radio")};
    for (const FavouriteList &f : std::as_const(m_store->favourites))
        names << f.name;
    return names;
}

QStringList ChannelModel::favouriteNames() const
{
    QStringList names;
    for (const FavouriteList &f : std::as_const(m_store->favourites))
        names << f.name;
    return names;
}

void ChannelModel::setEditing(bool editing)
{
    if (editing == m_editing)
        return;
    m_editing = editing;
    rebuild();
    emit editingChanged();
    emit viewChanged();
}

bool ChannelModel::canReorder() const
{
    return m_editing && m_filter.isEmpty() && !m_hdOnly && m_access == AnyAccess && (m_view == AllView || m_view >= FirstFavouriteView);
}

FavouriteList *ChannelModel::favouriteList(int view)
{
    const int f = view - FirstFavouriteView;
    return f >= 0 && f < m_store->favourites.size() ? &m_store->favourites[f] : nullptr;
}

void ChannelModel::moveRow(int from, int to)
{
    if (!canReorder() || from == to || from < 0 || to < 0 || from >= m_rows.size() || to >= m_rows.size())
        return;
    if (m_view == AllView) {
        // While editing, the rows of the full view are the store.
        m_store->move(m_rows[from], m_rows[to]);
    } else if (FavouriteList *f = favouriteList(m_view)) {
        const int a = int(f->keys.indexOf(m_store->channels[m_rows[from]].key));
        const int b = int(f->keys.indexOf(m_store->channels[m_rows[to]].key));
        if (a < 0 || b < 0)
            return;
        f->keys.move(a, b);
    }
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_rows = viewChannels(true);
    endMoveRows();
    updateNumbers();
    emit dataChanged(index(0), index(int(m_rows.size()) - 1), {NumberRole, ChannelIndexRole});
    emit changed();
    if (m_view == AllView)
        emit sorted();
}

void ChannelModel::emitRowChanged(int channelIndex)
{
    const int row = rowOfChannel(channelIndex);
    if (row >= 0)
        emit dataChanged(index(row), index(row));
}

void ChannelModel::rename(int channelIndex, const QString &name)
{
    if (channelIndex < 0 || channelIndex >= m_store->channels.size())
        return;
    Channel &c = m_store->channels[channelIndex];
    const QString trimmed = name.trimmed();
    c.name = trimmed.isEmpty() ? c.originalName : trimmed;
    emitRowChanged(channelIndex);
    emit changed();
}

void ChannelModel::setHidden(int channelIndex, bool hidden)
{
    if (channelIndex < 0 || channelIndex >= m_store->channels.size())
        return;
    m_store->channels[channelIndex].hidden = hidden;
    rebuild(); // numbers move, and without editing the row goes away
    emit changed();
}

void ChannelModel::removeChannel(int channelIndex)
{
    m_store->remove(channelIndex);
    rebuild();
    emit changed();
}

void ChannelModel::sortByName()
{
    m_store->sortByName();
    rebuild();
    emit changed();
    emit sorted();
}

void ChannelModel::sortByNumber()
{
    m_store->sortByLcn();
    rebuild();
    emit changed();
    emit sorted();
}

bool ChannelModel::isFavourite(int channelIndex, int list) const
{
    if (channelIndex < 0 || channelIndex >= m_store->channels.size() || list < 0 || list >= m_store->favourites.size())
        return false;
    return m_store->favourites[list].keys.contains(m_store->channels[channelIndex].key);
}

void ChannelModel::setFavourite(int channelIndex, int list, bool favourite)
{
    if (channelIndex < 0 || channelIndex >= m_store->channels.size() || list < 0 || list >= m_store->favourites.size())
        return;
    QStringList &keys = m_store->favourites[list].keys;
    const QString key = m_store->channels[channelIndex].key;
    if (favourite && !keys.contains(key))
        keys << key;
    else if (!favourite)
        keys.removeAll(key);
    if (m_view == FirstFavouriteView + list)
        rebuild();
    else
        emitRowChanged(channelIndex);
    emit changed();
}

int ChannelModel::addFavouriteList(const QString &name)
{
    const QString trimmed = name.trimmed();
    m_store->favourites << FavouriteList{trimmed.isEmpty() ? tr("Favourites") : trimmed, {}};
    emit viewNamesChanged();
    emit changed();
    return FirstFavouriteView + int(m_store->favourites.size()) - 1;
}

void ChannelModel::renameFavouriteList(int list, const QString &name)
{
    if (list < 0 || list >= m_store->favourites.size() || name.trimmed().isEmpty())
        return;
    m_store->favourites[list].name = name.trimmed();
    emit viewNamesChanged();
    emit changed();
}

void ChannelModel::removeFavouriteList(int list)
{
    if (list < 0 || list >= m_store->favourites.size())
        return;
    m_store->favourites.removeAt(list);
    if (m_view >= FirstFavouriteView + list) {
        m_view = m_view == FirstFavouriteView + list ? AllView : m_view - 1;
        emit viewChanged();
    }
    emit viewNamesChanged();
    rebuild();
    emit changed();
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
