#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include "SyncQueueModel.h"

// The transfer queue as the panel shows it: only the rows a ListView has
// to draw, so a 5000-song queue of collapsed albums creates a few dozen
// delegates instead of 5000. A row is listed when QueueEntryView would be
// visible: a group's first entry (it carries the header), entries of
// expanded groups, entries of groups of one, podcast removals and entries
// in flight. Every queue role passes through; `queueGroup` adds the row's
// group summary (SyncQueueModel::groupInfo).
class QueueDisplayModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(SyncQueueModel *source READ source WRITE setSource NOTIFY sourceChanged)
    // groupKey → true for expanded groups (the panel's own map).
    Q_PROPERTY(QVariantMap expandedGroups READ expandedGroups WRITE setExpandedGroups
                   NOTIFY expandedGroupsChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles { GroupInfoRole = Qt::UserRole + 1000 };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : int(m_rows.size());
    }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    SyncQueueModel *source() const { return m_source; }
    void setSource(SyncQueueModel *source);
    QVariantMap expandedGroups() const { return m_expanded; }
    void setExpandedGroups(const QVariantMap &groups);
    int count() const { return int(m_rows.size()); }
    // Source row shown at a display row (tests).
    int sourceRow(int row) const { return m_rows.value(row, -1); }

signals:
    void sourceChanged();
    void expandedGroupsChanged();
    void countChanged();

private:
    struct Group { int first = -1; int last = -1; int count = 0; };
    bool expanded(const QString &key) const;
    bool listed(int sourceRow) const;
    void rebuild();
    void sourceDataChanged(const QModelIndex &top, const QModelIndex &bottom,
                           const QList<int> &roles);
    void updateRows(int first, int last);
    void refreshGroups(const QSet<QString> &keys);
    int lowerBound(int sourceRow) const;

    QPointer<SyncQueueModel> m_source;
    QVariantMap m_expanded;
    QVector<int> m_rows;            // listed source rows, ascending
    QVector<QString> m_ids;         // their entry ids (to diff a rebuild)
    QHash<QString, Group> m_groups; // from the last rebuild
    mutable QHash<QString, QVariant> m_groupInfo;
};
