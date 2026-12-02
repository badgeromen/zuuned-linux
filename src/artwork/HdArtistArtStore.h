#pragma once

#include <QString>
#include <QVariantMap>

// Worker-only image IO. The caller commits the returned immutable manifest in
// its library transaction. Preparation never mutates an earlier revision.
namespace HdArtistArtStore {
// Picture IDs belong to their slot (thumbnail, gallery position) and are
// kept across revisions, whatever the new bytes: the HD caches pictures by
// ID and asks again for IDs it knows. previous is the revision being
// replaced; identity supplies the set, catalog and slot IDs when previous
// has none (the automatic set a first manual edit replaces).
QVariantMap prepare(const QString &root, const QVariantMap &draft,
                    const QVariantMap &previous, QString *error,
                    const QVariantMap &identity = {});
// Bounded file reads, hash and JPEG validation before taking USB ownership.
// The returned role maps contain a QByteArray named "jpeg".
QVariantMap readSnapshot(const QVariantMap &manifest, QString *error);
// Names that stand for "no artist": blank, Zuuned's "Unknown Artist" for
// untagged songs, and the key the HD stores for its own Unknown Artist. The
// HD files every untagged song under that one artist object, so a picture or
// catalog ID there would claim all of them; these names get no HD artwork.
bool isPlaceholderArtist(const QString &name);
}
