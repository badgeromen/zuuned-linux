#include "SongListModel.h"
#include "LocalTrackModel.h"

namespace {
// 0–25 for a–z, 26 for anything else, -1 for an empty value (MusicPage's
// letterOf files an empty value under "#" but never offers a letter for it).
int letterIndex(const QString &value) {
    if (value.isEmpty()) return -1;
    const char16_t c = value.at(0).toLower().unicode();
    return c >= u'a' && c <= u'z' ? int(c - u'a') : 26;
}
}

SongListModel::SongListModel(QObject *parent) : QAbstractListModel(parent) {}

int SongListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_shown.size());
}

QVariant SongListModel::data(const QModelIndex &index, int role) const {
    if (role != Qt::UserRole + 1 || !m_source || index.row() < 0 || index.row() >= m_shown.size())
        return {};
    return LocalTrackModel::rowMap(m_source->displayRows().at(m_shown.at(index.row())));
}

QHash<int, QByteArray> SongListModel::roleNames() const {
    return {{Qt::UserRole + 1, "song"}};
}

QObject *SongListModel::source() const { return m_source; }

void SongListModel::setSource(QObject *source) {
    auto *tracks = qobject_cast<LocalTrackModel *>(source);
    if (tracks == m_source) return;
    if (m_source) disconnect(m_source, nullptr, this, nullptr);
    m_source = tracks;
    if (m_source) connect(m_source, &LocalTrackModel::revisionChanged, this, &SongListModel::recompute);
    emit sourceChanged();
    recompute();
}

void SongListModel::setSearch(const QString &search) {
    if (search == m_search) return;
    m_search = search;
    emit searchChanged();
    recompute();
}

void SongListModel::setSortField(const QString &field) {
    if (field == m_sortField) return;
    m_sortField = field;
    emit sortFieldChanged();
    recompute();
}

void SongListModel::setSortAscending(bool ascending) {
    if (ascending == m_ascending) return;
    m_ascending = ascending;
    emit sortAscendingChanged();
    recompute();
}

void SongListModel::setLetter(const QString &letter) {
    if (letter == m_letter) return;
    m_letter = letter;
    emit letterChanged();
    recompute();
}

void SongListModel::recompute() {
    QVector<int> shown;
    bool seen[27] = {};
    if (m_source) {
        const QVector<LibTrack> &rows = m_source->displayRows();
        QString LibTrack::*letterField = m_sortField == QLatin1String("artist") ? &LibTrack::artist
            : m_sortField == QLatin1String("album") ? &LibTrack::album : &LibTrack::title;
        const int wanted = m_letter.isEmpty() ? -2
            : m_letter == QLatin1String("#") ? 26 : letterIndex(m_letter);
        if (m_search.isEmpty() && wanted == -2) shown.reserve(rows.size());
        const auto visit = [&](int position) {
            const LibTrack &t = rows.at(position);
            if (!m_search.isEmpty() && !t.title.contains(m_search, Qt::CaseInsensitive)
                && !t.artist.contains(m_search, Qt::CaseInsensitive)
                && !t.album.contains(m_search, Qt::CaseInsensitive))
                return;
            const int letter = letterIndex(t.*letterField);
            if (letter >= 0) seen[letter] = true;
            if (wanted == -2 || wanted == (letter < 0 ? 26 : letter)) shown.append(position);
        };
        if (m_source->orders().forField(m_sortField).size() == rows.size())
            m_source->orders().walk(m_sortField, m_ascending, visit);
    }
    QStringList letters;
    for (int i = 0; i < 26; ++i)
        if (seen[i]) letters.append(QString(QChar(u'a' + i)));
    if (seen[26]) letters.append(QStringLiteral("#"));

    const bool countChanged_ = shown.size() != m_shown.size();
    beginResetModel();
    m_shown = std::move(shown);
    endResetModel();
    if (countChanged_) emit countChanged();
    if (letters != m_letters) {
        m_letters = letters;
        emit availableLettersChanged();
    }
}

QVariantList SongListModel::items() const {
    QVariantList out;
    if (!m_source) return out;
    out.reserve(m_shown.size());
    for (int position : m_shown) out.append(LocalTrackModel::rowMap(m_source->displayRows().at(position)));
    return out;
}

QVariant SongListModel::get(int row) const {
    if (!m_source || row < 0 || row >= m_shown.size()) return {};
    return LocalTrackModel::rowMap(m_source->displayRows().at(m_shown.at(row)));
}
