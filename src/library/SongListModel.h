#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QStringList>
#include <QVector>
#include <QtQml/qqmlregistration.h>

class LocalTrackModel;

// The local library's Songs pivot (2026-11-15, library scale): search, sort
// and the A–Z filter run here over LocalTrackModel's prebuilt sort orders,
// and the list asks only for the rows it draws. MusicPage used to copy the
// whole library into JavaScript and sort it with localeCompare on every
// change and keystroke (100,000 songs: seconds each time).
//
// Same results as MusicPage's computeSongs + applyLetter: search matches
// title, artist or album ignoring case; sortField is title, artist, album
// or duration; the letter filter and availableLetters use the sort field
// (title when sorting by duration), "#" for anything not a–z. Each row is
// the rowsSnapshot map, exposed as the model's only role (modelData).
class SongListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QObject *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QString sortField READ sortField WRITE setSortField NOTIFY sortFieldChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending WRITE setSortAscending NOTIFY sortAscendingChanged)
    Q_PROPERTY(QString letter READ letter WRITE setLetter NOTIFY letterChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QStringList availableLetters READ availableLetters NOTIFY availableLettersChanged)

public:
    explicit SongListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QObject *source() const;
    void setSource(QObject *source);
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    QString sortField() const { return m_sortField; }
    void setSortField(const QString &field);
    bool sortAscending() const { return m_ascending; }
    void setSortAscending(bool ascending);
    QString letter() const { return m_letter; }
    void setLetter(const QString &letter);
    int count() const { return int(m_shown.size()); }
    QStringList availableLetters() const { return m_letters; }

    // Every shown row, in order (playing from the list queues all of it).
    Q_INVOKABLE QVariantList items() const;
    Q_INVOKABLE QVariant get(int row) const;

signals:
    void sourceChanged();
    void searchChanged();
    void sortFieldChanged();
    void sortAscendingChanged();
    void letterChanged();
    void countChanged();
    void availableLettersChanged();

private:
    void recompute();

    QPointer<LocalTrackModel> m_source;
    QString m_search, m_sortField = QStringLiteral("title"), m_letter;
    bool m_ascending = true;
    QVector<int> m_shown;   // positions in the source's displayed songs
    QStringList m_letters;
};
