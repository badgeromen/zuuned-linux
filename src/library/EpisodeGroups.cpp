#include "EpisodeGroups.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <climits>
#include <cstdlib>

namespace EpisodeGroups {
namespace {

// Lower is better; -1: never used for seasons.
int typeRank(int type) {
    switch (type) {
    case 7: return 0; // TV
    case 3: return 1; // DVD
    case 4: return 2; // digital
    case 6: return 3; // production
    case 1: return 4; // original air date
    default: return -1; // absolute numbering, story arcs, unknown
    }
}

struct Key {
    QStringList words;  // without the part number
    QString part;       // trailing number, "" when none
    QString full;
};

Key splitKey(const QString &title) {
    Key k;
    k.full = titleKey(title);
    k.words = k.full.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (!k.words.isEmpty()) {
        bool numeric = false;
        k.words.last().toInt(&numeric);
        if (numeric)
            k.part = k.words.takeLast();
    }
    return k;
}

double similarity(const Key &a, const Key &b) {
    const QSet<QString> sa(a.words.begin(), a.words.end());
    const QSet<QString> sb(b.words.begin(), b.words.end());
    if (sa.isEmpty() || sb.isEmpty())
        return 0;
    const int common = QSet<QString>(sa).intersect(sb).size();
    return double(common) / double(sa.size() + sb.size() - common);
}

} // namespace

QVector<TmdbEpisodeGroupInfo> candidates(const QVector<TmdbEpisodeGroupInfo> &infos,
                                         int maxLocalSeason, int limit) {
    QVector<TmdbEpisodeGroupInfo> out;
    for (const TmdbEpisodeGroupInfo &info : infos)
        if (typeRank(info.type) >= 0 && info.groupCount >= maxLocalSeason)
            out.append(info);
    std::stable_sort(out.begin(), out.end(),
                     [](const TmdbEpisodeGroupInfo &a, const TmdbEpisodeGroupInfo &b) {
                         return typeRank(a.type) < typeRank(b.type);
                     });
    if (out.size() > limit)
        out.resize(limit);
    return out;
}

QHash<int, QVector<TmdbEpisode>> bestSeasons(
    const QVector<QVector<TmdbEpisodeGroup>> &fetched, const QHash<int, int> &localSeasons) {
    QHash<int, QVector<TmdbEpisode>> best;
    int bestScore = INT_MAX;
    for (const QVector<TmdbEpisodeGroup> &groups : fetched) {
        QHash<int, const TmdbEpisodeGroup *> byOrder;
        for (const TmdbEpisodeGroup &group : groups)
            if (!byOrder.contains(group.order))
                byOrder.insert(group.order, &group);
        // Local season s is group order s (order 0 = specials) or s - 1.
        for (int shift : {0, 1}) {
            QHash<int, QVector<TmdbEpisode>> seasons;
            int score = 0;
            bool fits = true;
            for (auto it = localSeasons.constBegin(); it != localSeasons.constEnd(); ++it) {
                if (it.key() <= 0)
                    continue;
                const TmdbEpisodeGroup *group = byOrder.value(it.key() - shift, nullptr);
                if (!group || group->episodes.isEmpty()) {
                    fits = false;
                    break;
                }
                score += std::abs(it.value() - int(group->episodes.size()));
                seasons.insert(it.key(), group->episodes);
            }
            if (fits && !seasons.isEmpty() && score < bestScore) {
                bestScore = score;
                best = seasons;
            }
        }
    }
    return best;
}

QSet<int> seasonsFromGroup(const QHash<int, int> &localSeasons,
                           const QHash<int, int> &tmdbCounts,
                           const QHash<int, QVector<TmdbEpisode>> &grouped) {
    QSet<int> out;
    int ownMiss = 0, groupMiss = 0;
    for (auto it = localSeasons.constBegin(); it != localSeasons.constEnd(); ++it) {
        if (it.key() <= 0 || !grouped.contains(it.key()))
            continue;
        if (!tmdbCounts.contains(it.key())) {
            out.insert(it.key());
            continue;
        }
        ownMiss += std::abs(it.value() - tmdbCounts.value(it.key()));
        groupMiss += std::abs(it.value() - int(grouped.value(it.key()).size()));
    }
    if (groupMiss < ownMiss)
        for (auto it = grouped.constBegin(); it != grouped.constEnd(); ++it)
            out.insert(it.key());
    return out;
}

bool numbersOnward(const QVector<TmdbEpisode> &season) {
    if (season.isEmpty())
        return false;
    int first = INT_MAX;
    for (const TmdbEpisode &episode : season)
        first = std::min(first, episode.episodeNumber);
    return first > 1;
}

QString filenameTitle(const QString &filename) {
    static const QRegularExpression extension(QStringLiteral("\\.[A-Za-z0-9]{2,4}$"));
    static const QRegularExpression marker(
        QStringLiteral("(?:^|[^A-Za-z0-9])S\\d{1,2}[\\s._-]{0,3}E\\d{1,3}"
                       "(?:[\\s._-]{0,3}E\\d{1,3})*(?![0-9])"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression brackets(QStringLiteral("\\[[^\\]]*\\]|\\{[^}]*\\}"));
    static const QRegularExpression releaseTags(
        QStringLiteral("\\([^)]*\\b(?:\\d{3,4}p|[xh]\\.?26[45]|hevc|blu-?ray|web-?dl|web-?rip"
                       "|dvd-?rip|bd-?rip|hdtv)\\b[^)]*\\)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression edges(QStringLiteral("^[\\s._-]+|[\\s._-]+$"));
    // Everything from the first release tag on ("Clean Part 2 1080p NF WEB-DL").
    static const QRegularExpression releaseTail(
        QStringLiteral("(?:^|\\s)(?:\\d{3,4}p|[xh]\\.?26[45]|hevc|blu-?ray|web-?dl|web-?rip"
                       "|dvd-?rip|bd-?rip|hdtv)\\b.*$"),
        QRegularExpression::CaseInsensitiveOption);

    QString name = filename;
    name.remove(extension);
    const QRegularExpressionMatch m = marker.match(name);
    if (!m.hasMatch())
        return {};
    QString rest = name.mid(m.capturedEnd());
    rest.remove(brackets);
    rest.remove(releaseTags);
    if (!rest.contains(QLatin1Char(' '))) {
        rest.replace(QLatin1Char('.'), QLatin1Char(' '));
        rest.replace(QLatin1Char('_'), QLatin1Char(' '));
    }
    rest.remove(releaseTail);
    rest.remove(edges);
    return rest.simplified();
}

QString titleKey(const QString &title) {
    static const QRegularExpression parenPart(
        QStringLiteral("\\(\\s*(?:pt|part)?\\.?\\s*(\\d+)\\s*\\)"));
    static const QRegularExpression wordPart(QStringLiteral("\\b(?:pt|part)\\.?\\s*(\\d+)\\b"));
    static const QRegularExpression tags(QStringLiteral(
        "\\b(?:\\d{3,4}p|[xh]\\.?26[45]|hevc|web-?dl|web-?rip|blu-?ray|bd-?rip|br-?rip"
        "|dvd-?rip|hdtv|10-?bit)\\b"));
    static const QRegularExpression other(QStringLiteral("[^a-z0-9]+"));
    static const QSet<QString> articles = {QStringLiteral("a"), QStringLiteral("an"),
                                           QStringLiteral("the"), QStringLiteral("and")};

    const QString decomposed = title.normalized(QString::NormalizationForm_KD);
    QString t;
    t.reserve(decomposed.size());
    for (const QChar c : decomposed)
        if (c.category() != QChar::Mark_NonSpacing)
            t.append(c);
    t = t.toLower();
    for (const QChar apostrophe : {QChar(0x2019), QChar(0x2018), QChar(0x00B4),
                                   QChar(0x0060), QChar(0x0027)})
        t.remove(apostrophe);
    t.replace(parenPart, QStringLiteral(" \\1 "));
    t.replace(wordPart, QStringLiteral(" \\1 "));
    t.replace(tags, QStringLiteral(" "));
    t.replace(other, QStringLiteral(" "));
    QStringList words;
    for (const QString &word : t.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (!articles.contains(word))
            words.append(word);
    return words.join(QLatin1Char(' '));
}

const TmdbEpisode *matchTitle(const QVector<TmdbEpisode> &season, const QString &filename,
                              int episode, bool allowClose) {
    const Key local = splitKey(filenameTitle(filename));
    if (local.full.isEmpty())
        return nullptr;

    QVector<Key> keys;
    keys.reserve(season.size());
    for (const TmdbEpisode &candidate : season)
        keys.append(splitKey(candidate.name));

    int exact = -1;
    for (int i = 0; i < keys.size(); ++i) {
        if (keys[i].full != local.full)
            continue;
        if (exact < 0 || i == episode - 1)
            exact = i;
    }
    if (exact >= 0)
        return &season[exact];
    if (!allowClose)
        return nullptr;

    int bestIndex = -1;
    double best = 0, second = 0;
    for (int i = 0; i < keys.size(); ++i) {
        if (keys[i].part != local.part)
            continue;
        const double score = similarity(local, keys[i]);
        if (score > best) {
            second = best;
            best = score;
            bestIndex = i;
        } else if (score > second) {
            second = score;
        }
    }
    if (bestIndex >= 0 && best >= 0.6 && best > second)
        return &season[bestIndex];
    return nullptr;
}

const TmdbEpisode *matchEpisode(const QVector<TmdbEpisode> &season, const QString &filename,
                                int episode, bool positionAllowed) {
    if (const TmdbEpisode *byTitle = matchTitle(season, filename, episode, true))
        return byTitle;
    if (positionAllowed && episode >= 1 && episode <= season.size())
        return &season[episode - 1];
    return nullptr;
}

} // namespace EpisodeGroups
