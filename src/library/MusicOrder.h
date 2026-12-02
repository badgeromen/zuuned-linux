#pragma once

#include "LibraryTypes.h"

#include <QCollator>
#include <QLocale>
#include <QVector>

#include <algorithm>
#include <numeric>

// The Songs list's four sort orders, as positions into the displayed songs
// (2026-11-15, library scale). Built once per library refresh, off the
// window's thread when the refresh is: sorting 100,000 songs with
// JavaScript's localeCompare on every keystroke froze the window for
// seconds. Text sorts like localeCompare(…, {sensitivity: "base"}) in the
// current locale, an empty value first. Equal values keep library order in
// both directions, as the stable JavaScript sort did: descending reads the
// runs of equal values backwards, each run forwards.
struct MusicOrders {
    QVector<int> title, artist, album, duration;
    // runStart[i]: order[i] starts a run of equal values (same layout).
    QVector<bool> titleRuns, artistRuns, albumRuns, durationRuns;

    static MusicOrders build(const QVector<LibTrack> &rows) {
        MusicOrders orders;
        QCollator collator{QLocale()};
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        orders.title = byText(rows, &LibTrack::title, collator, &orders.titleRuns);
        orders.artist = byText(rows, &LibTrack::artist, collator, &orders.artistRuns);
        orders.album = byText(rows, &LibTrack::album, collator, &orders.albumRuns);
        orders.duration = identity(rows.size());
        std::stable_sort(orders.duration.begin(), orders.duration.end(), [&rows](int a, int b) {
            return rows.at(a).durationMs < rows.at(b).durationMs;
        });
        orders.durationRuns = runs(orders.duration, [&rows](int a, int b) {
            return rows.at(a).durationMs == rows.at(b).durationMs;
        });
        return orders;
    }

    const QVector<int> &forField(const QString &field) const {
        if (field == QLatin1String("artist")) return artist;
        if (field == QLatin1String("album")) return album;
        if (field == QLatin1String("duration")) return duration;
        return title;
    }
    const QVector<bool> &runsForField(const QString &field) const {
        if (field == QLatin1String("artist")) return artistRuns;
        if (field == QLatin1String("album")) return albumRuns;
        if (field == QLatin1String("duration")) return durationRuns;
        return titleRuns;
    }
    // Calls visit(position) in the field's order, descending if asked.
    template <typename Visit>
    void walk(const QString &field, bool ascending, Visit visit) const {
        const QVector<int> &order = forField(field);
        if (ascending) {
            for (int position : order) visit(position);
            return;
        }
        const QVector<bool> &starts = runsForField(field);
        for (qsizetype end = order.size(); end > 0;) {
            qsizetype begin = end - 1;
            while (begin > 0 && !starts.at(begin)) --begin;
            for (qsizetype i = begin; i < end; ++i) visit(order.at(i));
            end = begin;
        }
    }

private:
    static QVector<int> identity(qsizetype size) {
        QVector<int> order(size);
        std::iota(order.begin(), order.end(), 0);
        return order;
    }
    template <typename Equal>
    static QVector<bool> runs(const QVector<int> &order, Equal equal) {
        QVector<bool> starts(order.size(), true);
        for (qsizetype i = 1; i < order.size(); ++i) starts[i] = !equal(order.at(i - 1), order.at(i));
        return starts;
    }
    static QVector<int> byText(const QVector<LibTrack> &rows, QString LibTrack::*field,
                               const QCollator &collator, QVector<bool> *starts) {
        // One collation key per song, then byte comparisons: comparing
        // strings through the collator inside the sort costs several times more.
        QVector<QCollatorSortKey> keys;
        keys.reserve(rows.size());
        for (const LibTrack &row : rows) keys.append(collator.sortKey(row.*field));
        QVector<int> order = identity(rows.size());
        std::stable_sort(order.begin(), order.end(), [&keys](int a, int b) {
            return keys.at(a).compare(keys.at(b)) < 0;
        });
        *starts = runs(order, [&keys](int a, int b) { return keys.at(a).compare(keys.at(b)) == 0; });
        return order;
    }
};
