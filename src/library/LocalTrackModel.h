#pragma once

#include <QAbstractListModel>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include "LibraryTypes.h"
#include "MusicOrder.h"

#include <QHash>

#include <memory>

// Local library tracks for QML — same idiom as TrackModel (device), with
// library identity + filepath so rows can be played/queued/synced.
class LocalTrackModel : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    // The local library's model, with the lookups below: QML pages use
    // them instead of a whole-library JavaScript copy (rowsSnapshot) and
    // keep that path for the Zune's library and test stand-ins.
    Q_PROPERTY(bool indexed READ indexed CONSTANT)
    Q_PROPERTY(quint64 revision READ revision NOTIFY revisionChanged)

public:
    enum Roles {
        LibraryIdRole = Qt::UserRole + 1,
        FilepathRole,
        TitleRole,
        ArtistRole,
        AlbumArtistRole,
        AlbumRole,
        GenreRole,
        DurationMsRole,
        TrackNumberRole,
        YearRole,
        DiscNumberRole,
    };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : m_displayRows.size();
    }

    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setRows(QVector<LibTrack> rows);
    // Rows already grouped into verified copies (LocalMusicCopies::groupRows),
    // e.g. on a worker thread.
    void setGroupedRows(QVector<LibTrack> rows, QVector<LibTrack> displayRows,
                        QHash<qint64, qint64> representatives, MusicOrders orders);
    bool indexed() const { return true; }
    quint64 revision() const { return m_revision; }
    const MusicOrders &orders() const { return m_orders; }
    static QVariantMap rowMap(const LibTrack &t);

    // Displayed songs (rowsSnapshot keys), in library order. Each is the
    // whole-library filter MusicPage used to run in JavaScript:
    //   artist: owner (album artist, else artist, else "Unknown Artist") or
    //           artist equal to name;  genre: genre equal to name;
    //   album:  owner and album (else "Unknown Album") equal ignoring case.
    Q_INVOKABLE QVariantList artistRows(const QString &name) const;
    Q_INVOKABLE QVariantList genreRows(const QString &name) const;
    Q_INVOKABLE QVariantList albumRows(const QString &name, const QString &artist) const;
    // Up to `limit` distinct albums of a genre, in library order:
    // {artist, album, filepath, itemId: 0} (the genre tile mosaic).
    Q_INVOKABLE QVariantList genreAlbumRefs(const QString &genre, int limit = 4) const;
    // The displayed song with this libraryId; undefined when absent.
    Q_INVOKABLE QVariant rowById(double id) const;
    // Those of `ids` present, in the order given.
    Q_INVOKABLE QVariantList rowsByIds(const QVariantList &ids) const;

    const QVector<LibTrack> &rows() const { return m_rows; }
    const QVector<LibTrack> &displayRows() const { return m_displayRows; }
    qint64 representativeId(qint64 id) const { return m_representatives.value(id, id); }

    // Whole-library snapshot for QML in ONE call. Replaces the QML
    // Instantiator that materialized a QObject PER ROW — at 40k tracks
    // that froze the UI thread and ballooned memory unboundedly (the
    // deleteLater backlog never drained). Same keys as the device
    // TrackModel's snapshot so MusicPage stays source-agnostic.
    Q_INVOKABLE QVariantList rowsSnapshot() const;

signals:
    void revisionChanged();

private:
    struct Index {
        QHash<qint64, int> byId;
        QHash<QString, QVector<int>> byOwner, byArtist, byGenre, byAlbum;
    };
    // Built on first use after each change (most refreshes never need it).
    const Index &lookup() const;
    QVariantList rowsAt(QVector<int> positions) const;
    mutable std::unique_ptr<Index> m_index;
    MusicOrders m_orders;
    quint64 m_revision = 0;
    QVector<LibTrack> m_rows;
    // Keep source IDs available to saved playlists and metadata editing.
    QVector<LibTrack> m_displayRows;
    QHash<qint64, qint64> m_representatives;
};
