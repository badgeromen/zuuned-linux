#include "QueueDisplayModel.h"

#include <QSet>

#include <algorithm>

namespace {
// QueueEntryView's entryInFlight: such rows show even in a collapsed group.
bool inFlight(const QString &status) {
    return status == QLatin1String("preparing") || status == QLatin1String("transcoding")
        || status == QLatin1String("syncing") || status == QLatin1String("removing");
}
}

QHash<int, QByteArray> QueueDisplayModel::roleNames() const {
    auto names = SyncQueueModel::queueRoleNames();
    names.insert(GroupInfoRole, "queueGroup");
    return names;
}

QVariant QueueDisplayModel::data(const QModelIndex &index, int role) const {
    if (!m_source || !index.isValid() || index.row() >= m_rows.size())
        return {};
    const int row = m_rows[index.row()];
    if (row >= m_source->rowCount())
        return {};
    if (role != GroupInfoRole)
        return m_source->dataAt(row, role);
    const QString &key = m_source->groupKeyAt(row);
    auto info = m_groupInfo.constFind(key);
    if (info == m_groupInfo.constEnd())
        info = m_groupInfo.insert(key, m_source->groupInfo(key));
    return info.value();
}

void QueueDisplayModel::setSource(SyncQueueModel *source) {
    if (m_source == source)
        return;
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    beginResetModel();
    m_source = source;
    m_rows.clear();
    m_ids.clear();
    m_groups.clear();
    m_groupInfo.clear();
    if (m_source) {
        connect(m_source, &QAbstractItemModel::rowsInserted, this, &QueueDisplayModel::rebuild);
        connect(m_source, &QAbstractItemModel::rowsRemoved, this, &QueueDisplayModel::rebuild);
        connect(m_source, &QAbstractItemModel::rowsMoved, this, &QueueDisplayModel::rebuild);
        connect(m_source, &QAbstractItemModel::modelReset, this, &QueueDisplayModel::rebuild);
        connect(m_source, &QAbstractItemModel::layoutChanged, this, &QueueDisplayModel::rebuild);
        connect(m_source, &QAbstractItemModel::dataChanged, this, &QueueDisplayModel::sourceDataChanged);
        connect(m_source, &QObject::destroyed, this, [this] { setSource(nullptr); });
    }
    endResetModel();
    rebuild();
    emit sourceChanged();
    emit countChanged();
}

bool QueueDisplayModel::expanded(const QString &key) const {
    return m_expanded.value(key).toBool();
}

void QueueDisplayModel::setExpandedGroups(const QVariantMap &groups) {
    if (groups == m_expanded)
        return;
    QSet<QString> changed;
    for (auto it = groups.cbegin(); it != groups.cend(); ++it)
        if (it.value().toBool() != expanded(it.key())) changed.insert(it.key());
    for (auto it = m_expanded.cbegin(); it != m_expanded.cend(); ++it)
        if (it.value().toBool() && !groups.value(it.key()).toBool()) changed.insert(it.key());
    m_expanded = groups;
    emit expandedGroupsChanged();
    for (const QString &key : std::as_const(changed)) {
        const Group group = m_groups.value(key);
        if (group.count >= 2)
            updateRows(group.first, group.last);
    }
}

// Same test as QueueEntryView's `visible: headerShown || rowShown`.
bool QueueDisplayModel::listed(int sourceRow) const {
    const SyncQueueEntry &e = m_source->entryAt(sourceRow);
    if (e.type == QLatin1String("podcast-removal"))
        return true;
    const QString &key = m_source->groupKeyAt(sourceRow);
    const Group group = m_groups.value(key);
    if (group.count < 2 || group.first == sourceRow)
        return true;
    return expanded(key) || inFlight(m_source->statusAt(sourceRow));
}

int QueueDisplayModel::lowerBound(int sourceRow) const {
    return int(std::lower_bound(m_rows.cbegin(), m_rows.cend(), sourceRow) - m_rows.cbegin());
}

// After rows came or went: list again, then tell views only what changed
// (rows keep their relative order, so one merge pass finds it).
void QueueDisplayModel::rebuild() {
    const int before = m_rows.size();
    QHash<QString, Group> groups;
    const int n = m_source ? m_source->rowCount() : 0;
    for (int r = 0; r < n; ++r) {
        Group &group = groups[m_source->groupKeyAt(r)];
        if (group.first < 0) group.first = r;
        group.last = r;
        ++group.count;
    }
    m_groups = std::move(groups);
    m_groupInfo.clear();

    QVector<int> rows;
    QVector<QString> ids;
    for (int r = 0; r < n; ++r) {
        if (!listed(r)) continue;
        rows.append(r);
        ids.append(m_source->entryAt(r).entryId);
    }

    const QSet<QString> oldIds(m_ids.cbegin(), m_ids.cend());
    const QSet<QString> newIds(ids.cbegin(), ids.cend());
    int i = 0, j = 0;
    while (i < m_ids.size() || j < ids.size()) {
        if (i < m_ids.size() && j < ids.size() && m_ids[i] == ids[j]) {
            m_rows[i++] = rows[j++];
            continue;
        }
        if (i < m_ids.size() && !newIds.contains(m_ids[i])) {
            int k = i;
            while (k < m_ids.size() && !newIds.contains(m_ids[k])) ++k;
            beginRemoveRows({}, i, k - 1);
            m_ids.remove(i, k - i);
            m_rows.remove(i, k - i);
            endRemoveRows();
            continue;
        }
        if (j < ids.size() && !oldIds.contains(ids[j])) {
            int k = j;
            while (k < ids.size() && !oldIds.contains(ids[k])) ++k;
            beginInsertRows({}, i, i + (k - j) - 1);
            m_ids.insert(i, k - j, QString());
            m_rows.insert(i, k - j, 0);
            std::copy(ids.cbegin() + j, ids.cbegin() + k, m_ids.begin() + i);
            std::copy(rows.cbegin() + j, rows.cbegin() + k, m_rows.begin() + i);
            endInsertRows();
            i += k - j;
            j = k;
            continue;
        }
        // Entries never change places; if they somehow did, start over.
        beginResetModel();
        m_ids = ids;
        m_rows = rows;
        endResetModel();
        break;
    }
    // Group sizes and first entries may have moved for any listed row.
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1), {GroupInfoRole});
    if (m_rows.size() != before)
        emit countChanged();
}

void QueueDisplayModel::sourceDataChanged(const QModelIndex &top, const QModelIndex &bottom,
                                          const QList<int> &roles) {
    if (!m_source)
        return;
    const int first = std::max(0, top.row());
    const int last = std::min(bottom.row(), m_source->rowCount() - 1);
    if (first > last)
        return;
    if (roles.isEmpty() || roles.contains(SyncQueueModel::GroupKeyRole)) {
        rebuild();                    // the entry may have changed groups
    } else if (roles.contains(SyncQueueModel::StatusRole)) {
        updateRows(first, last);
        QSet<QString> keys;
        for (int r = first; r <= last; ++r) keys.insert(m_source->groupKeyAt(r));
        refreshGroups(keys);
    }
    const int a = lowerBound(first);
    const int b = lowerBound(last + 1) - 1;
    if (a <= b)
        emit dataChanged(index(a), index(b), roles);
}

// Lists or unlists source rows [first, last] after their status or group
// expansion changed. Neighbouring changes go to views as one range.
void QueueDisplayModel::updateRows(int first, int last) {
    const int before = m_rows.size();
    int cursor = lowerBound(first);
    QVector<int> adding;
    int addAt = 0, dropAt = 0, dropping = 0;
    const auto flush = [&] {
        if (!adding.isEmpty()) {
            beginInsertRows({}, addAt, addAt + int(adding.size()) - 1);
            for (int k = 0; k < adding.size(); ++k) {
                m_rows.insert(addAt + k, adding[k]);
                m_ids.insert(addAt + k, m_source->entryAt(adding[k]).entryId);
            }
            endInsertRows();
            cursor += adding.size();
            adding.clear();
        }
        if (dropping) {
            beginRemoveRows({}, dropAt, dropAt + dropping - 1);
            m_rows.remove(dropAt, dropping);
            m_ids.remove(dropAt, dropping);
            endRemoveRows();
            cursor -= dropping;
            dropping = 0;
        }
    };
    for (int r = first; r <= last; ++r) {
        const bool shown = cursor < m_rows.size() && m_rows[cursor] == r;
        const bool want = listed(r);
        if (shown && want) {
            flush();
            ++cursor;
        } else if (shown) {
            if (!adding.isEmpty()) flush();
            if (!dropping) dropAt = cursor;
            ++dropping;
            ++cursor;
        } else if (want) {
            if (dropping) flush();
            if (adding.isEmpty()) addAt = cursor;
            adding.append(r);
        }
    }
    flush();
    if (m_rows.size() != before)
        emit countChanged();
}

// Status counts changed in these groups: their summaries are read again.
void QueueDisplayModel::refreshGroups(const QSet<QString> &keys) {
    int a = int(m_rows.size()), b = -1;
    for (const QString &key : keys) {
        m_groupInfo.remove(key);
        const Group group = m_groups.value(key);
        if (group.count == 0) continue;
        a = std::min(a, lowerBound(group.first));
        b = std::max(b, lowerBound(group.last + 1) - 1);
    }
    if (a <= b)
        emit dataChanged(index(a), index(b), {GroupInfoRole});
}
