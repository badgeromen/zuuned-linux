#include "SyncEngine.h"
#include "DeviceService.h"
#include "LibraryService.h"
#include "artwork/HdArtistArtStore.h"
#include "artwork/HdArtistRepairRecords.h"
#include "artwork/HdArtworkRecords.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QUuid>

// Pictures for artists already on a Zune HD (see DeviceWorkerHdRepair.cpp).
// The HD's artist list is read after each connection; artists Zuuned has
// pictures for that the HD lacks are counted for the device panel. The
// review plans them (read-only); the user ticks artists and confirms; the
// plans are saved before the next sync runs them. Nothing here touches USB.

namespace {
bool hdConnected(const DeviceService *device) {
    return device && device->connected() && device->deviceFamily() == 0x06 && !device->deviceSerial().isEmpty();
}
}

void SyncEngine::requestHdArtistList() {
    if (!hdConnected(m_device) || !m_library || !m_device->libraryError().isEmpty()) {
        if (!m_hdArtists.isEmpty() || !m_hdRepairCandidates.isEmpty() || m_hdRepairWaiting || m_hdPicturesWaiting) {
            m_hdArtists.clear(); m_hdRepairCandidates.clear(); m_hdRepairWaiting = 0; m_hdPicturesWaiting = 0;
            if (m_hdReviewState == "reading" || m_hdReviewState == "ready") {
                m_hdReviewState = "error";
                m_hdReviewError = QStringLiteral("The Zune was disconnected. Reconnect it and review again.");
            }
            emit hdRepairChanged();
        }
        m_hdListSerial.clear(); m_hdListGeneration = 0;
        return;
    }
    const auto serial = m_device->deviceSerial();
    const auto generation = m_device->spokenGeneration();
    if (m_hdListPending || (serial == m_hdListSerial && generation == m_hdListGeneration)) return;
    m_hdListSerial = serial; m_hdListGeneration = generation; m_hdListPending = true;
    m_hdArtists.clear();
    emit workerListHdArtists(serial, generation);
}

void SyncEngine::onHdArtistsListed(const QString &serial, quint64 generation,
                                   const QVariantList &artists, const QString &error) {
    if (serial != m_hdListSerial || generation != m_hdListGeneration) return;
    m_hdListPending = false;
    if (!error.isEmpty()) {
        fprintf(stderr, "[hd-artwork] picture repair hint unavailable: %s\n", qPrintable(error));
        m_hdArtists.clear();
    } else {
        m_hdArtists = artists;
        // Artists on the HD without a prepared set yet: prepare one in the
        // background, so the count is complete once discovery answers. An
        // artist the library has no portrait or album cover for may get its
        // first album's cover from the Zune itself, read first (only for
        // artists without any saved set, so a big HD costs no reads later).
        QStringList covers;
        if (m_library)
            for (const auto &value : artists) {
                const auto name = value.toMap().value("name").toString();
                if (HdArtistArtStore::isPlaceholderArtist(name) || !m_library->hdArtistArtworkEnabled(name)
                    || !m_library->hdArtistArtwork(name).isEmpty()) continue;
                if (m_library->hdArtistNeedsDeviceCover(name)) covers.append(name);
                else m_library->requestHdArtistArtwork(name, false);
            }
        m_hdCoverArtists = covers;
        if (!covers.isEmpty()) emit workerReadHdAlbumCovers(serial, generation, covers);
    }
    refreshHdRepairs();
}

void SyncEngine::onHdAlbumCoversRead(const QString &serial, quint64 generation,
                                     const QVariantList &covers, const QString &error) {
    if (serial != m_hdListSerial || generation != m_hdListGeneration || !m_library) return;
    if (!error.isEmpty())
        fprintf(stderr, "[hd-artwork] album covers from the Zune: %s\n", qPrintable(error));
    QSet<QString> found;
    for (const auto &value : covers) {
        const auto cover = value.toMap();
        const auto artist = cover.value("artist").toString();
        if (!m_hdCoverArtists.contains(artist)) continue;
        found.insert(artist);
        m_library->requestHdArtistArtwork(artist, false, cover);
    }
    // No cover on the Zune either: the providers alone.
    for (const auto &artist : std::as_const(m_hdCoverArtists))
        if (!found.contains(artist)) m_library->requestHdArtistArtwork(artist, false);
    m_hdCoverArtists.clear();
}

// Which artists the HD lacks pictures for, and how many repairs wait.
void SyncEngine::refreshHdRepairs() {
    m_hdRepairCandidates.clear();
    m_hdRepairWaiting = 0;
    m_hdPicturesWaiting = 0;
    if (hdConnected(m_device) && m_library) {
        const auto serial = m_device->deviceSerial();
        bool readable = true;
        const auto records = HdArtistRepairRecords::load(serial, &readable);
        QSet<QString> recorded;
        for (const auto &record : records) {
            const auto key = record.value("artist").toString().toLower();
            if (HdArtistRepairRecords::open(record)) { ++m_hdRepairWaiting; recorded.insert(key); }
            else if (HdArtistRepairRecords::stuck(record)) recorded.insert(key);
        }
        const auto pending = HdArtworkRecords::pendingArtists(serial);
        QSet<QString> carried;   // catalog IDs already on the HD
        QHash<QString, int> names;
        for (const auto &value : std::as_const(m_hdArtists)) {
            const auto entry = value.toMap();
            if (!entry.value("catalogGuid").toString().isEmpty()) carried.insert(entry.value("catalogGuid").toString().toLower());
            names[entry.value("name").toString().trimmed().toLower()]++;
        }
        for (const auto &value : std::as_const(m_hdArtists)) {
            const auto entry = value.toMap();
            const auto name = entry.value("name").toString();
            const auto key = name.toLower();
            // Waiting with the catalog ID it still carries: the next sync
            // gives it a session of its own.
            if (readable && pending.contains(key) && !recorded.contains(key)
                && HdArtworkRecords::pendingWantsSession(pending.value(key).toMap())
                && pending.value(key).toMap().value("catalogGuid").toString().toLower()
                       == entry.value("catalogGuid").toString().toLower()
                && m_library->hdArtistArtworkEnabled(name) && !m_library->hdArtistArtwork(name).isEmpty())
                ++m_hdPicturesWaiting;
            if (!readable || HdArtistArtStore::isPlaceholderArtist(name) || recorded.contains(key)
                || names.value(name.trimmed().toLower()) > 1 || !m_library->hdArtistArtworkEnabled(name)) continue;
            const auto manifest = m_library->hdArtistArtwork(name);
            if (manifest.isEmpty()) continue;
            const auto onDevice = entry.value("catalogGuid").toString().toLower();
            QString reason;
            QFile receipt(HdArtworkRecords::deliveryPath(serial, name));
            if (!onDevice.isEmpty() && receipt.open(QIODevice::ReadOnly) && receipt.size() <= 65536) {
                // The HD took a whole set from Zuuned; offer it again only
                // when the pictures changed since.
                const auto record = QJsonDocument::fromJson(receipt.readAll()).toVariant().toMap();
                if (record.value("revision") == manifest.value("revision")) continue;
                reason = "changed";
            } else if (onDevice.isEmpty()) {
                reason = "none";
            } else if (pending.contains(key)) {
                continue;   // created with its ID; the HD still asks for it
            } else {
                reason = "unconfirmed";
            }
            // The new entry needs a catalog ID no artist on the HD carries.
            auto guid = manifest.value("catalogGuid").toString().toLower();
            if (guid.isEmpty() || carried.contains(guid)) guid = QUuid::createUuid().toString(QUuid::WithoutBraces);
            m_hdRepairCandidates.append(QVariantMap{{"artist", name}, {"reason", reason}, {"catalogGuid", guid}});
        }
        if (!readable)
            fprintf(stderr, "[hd-artwork] the picture repair records for this Zune are unreadable; no repair is offered\n");
    }
    emit hdRepairChanged();
}

int SyncEngine::hdRepairCount(const QString &reason) const {
    int n = 0;
    for (const auto &candidate : m_hdRepairCandidates) n += candidate.value("reason").toString() == reason;
    return n;
}

void SyncEngine::reviewHdArtistRepairs() {
    const auto fail = [&](const QString &why) {
        m_hdReviewState = "error"; m_hdReviewError = why; m_hdReview.clear(); m_hdReviewPlans.clear();
        emit hdRepairChanged();
    };
    if (!hdConnected(m_device)) { fail(QStringLiteral("Connect the Zune HD first.")); return; }
    if (m_isSyncing || m_device->busy()) { fail(QStringLiteral("Wait for the Zune to finish what it is doing, then review again.")); return; }
    if (m_hdReviewState == "reading") return;
    m_hdReview.clear(); m_hdReviewPlans.clear(); m_hdReviewError.clear();
    if (m_hdRepairCandidates.isEmpty()) { m_hdReviewState = "ready"; emit hdRepairChanged(); return; }
    QVariantList requests;
    for (const auto &candidate : std::as_const(m_hdRepairCandidates))
        requests.append(QVariantMap{{"artist", candidate.value("artist")}, {"catalogGuid", candidate.value("catalogGuid")}});
    m_hdReviewToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_hdReviewSerial = m_device->deviceSerial();
    m_hdReviewGeneration = m_device->spokenGeneration();
    m_hdReviewState = "reading";
    emit hdRepairChanged();
    emit workerPlanHdArtistRepairs(m_hdReviewToken, m_hdReviewSerial, m_hdReviewGeneration, requests);
}

void SyncEngine::onHdArtistRepairsPlanned(const QString &token, const QString &serial, quint64 generation,
                                          const QVariantList &rows, const QString &error) {
    if (token != m_hdReviewToken || m_hdReviewState != "reading") return;
    if (serial != m_hdReviewSerial || generation != m_hdReviewGeneration || !hdConnected(m_device)
        || m_device->deviceSerial() != serial) {
        m_hdReviewState = "error";
        m_hdReviewError = QStringLiteral("The Zune changed during the review. Reconnect it and review again.");
        emit hdRepairChanged();
        return;
    }
    if (!error.isEmpty()) {
        m_hdReviewState = "error";
        m_hdReviewError = error;
        emit hdRepairChanged();
        return;
    }
    QHash<QString, QString> reasons;
    for (const auto &candidate : std::as_const(m_hdRepairCandidates))
        reasons.insert(candidate.value("artist").toString().toLower(), candidate.value("reason").toString());
    for (const auto &value : rows) {
        const auto row = value.toMap();
        const auto artist = row.value("artist").toString();
        const bool planned = row.value("status").toInt() == 0 && !row.value("plan").toByteArray().isEmpty();
        const auto reason = reasons.value(artist.toLower());
        if (planned) m_hdReviewPlans.insert(artist.toLower(), row);
        m_hdReview.append(QVariantMap{{"artist", artist}, {"reason", reason}, {"planned", planned},
            {"albums", row.value("albums")}, {"songs", row.value("songs")}, {"message", row.value("message")},
            // Artists with no pictures on the HD are ticked; the others are
            // the user's call (they may show older pictures now).
            {"selected", planned && reason == "none"}});
    }
    m_hdReviewState = "ready";
    emit hdRepairChanged();
}

QVariantMap SyncEngine::confirmHdArtistRepairs(const QStringList &artists) {
    if (m_hdReviewState != "ready" || !hdConnected(m_device) || m_device->deviceSerial() != m_hdReviewSerial
        || m_device->spokenGeneration() != m_hdReviewGeneration)
        return {{"saved", 0}, {"error", QStringLiteral("The Zune changed since the review. Review again.")}};
    if (m_isSyncing) return {{"saved", 0}, {"error", QStringLiteral("Wait for the sync to finish.")}};
    int saved = 0;
    QStringList failed;
    const auto now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    for (const auto &artist : artists) {
        const auto row = m_hdReviewPlans.value(artist.toLower());
        if (row.isEmpty()) continue;
        const QVariantMap record{{"serial", m_hdReviewSerial}, {"artist", row.value("artist")},
            {"catalogGuid", row.value("catalogGuid").toString().toLower()},
            {"plan", QString::fromLatin1(row.value("plan").toByteArray().toBase64())},
            {"albums", row.value("albums")}, {"songs", row.value("songs")}, {"oldHandle", row.value("oldHandle")},
            {"state", "approved"}, {"everWrote", false}, {"sessions", 0}, {"approvedAt", now}};
        if (HdArtistRepairRecords::save(record)) ++saved; else failed.append(artist);
    }
    fprintf(stderr, "[hd-artwork] picture repair confirmed for %d artist%s%s\n", saved, saved == 1 ? "" : "s",
            failed.isEmpty() ? "" : qPrintable(QStringLiteral("; could not save %1").arg(failed.join(", "))));
    m_hdReviewState.clear(); m_hdReview.clear(); m_hdReviewPlans.clear();
    refreshHdRepairs();
    QVariantMap out{{"saved", saved}};
    if (!failed.isEmpty())
        out.insert("error", QStringLiteral("Zuuned could not save the repair for %1. Nothing was changed for them.").arg(failed.join(", ")));
    return out;
}

void SyncEngine::closeHdArtistRepairReview() {
    if (m_hdReviewState.isEmpty()) return;
    m_hdReviewState.clear(); m_hdReview.clear(); m_hdReviewPlans.clear(); m_hdReviewError.clear();
    m_hdReviewToken.clear();
    emit hdRepairChanged();
}

// Every repair still to run or waiting for pictures, with the pictures to
// answer for it, pinned when the album step starts.
QVariantList SyncEngine::hdRepairManifests() const {
    QVariantList out;
    if (!m_library || m_sendDeviceSerial.isEmpty()) return out;
    for (const auto &record : HdArtistRepairRecords::load(m_sendDeviceSerial)) {
        if (!HdArtistRepairRecords::open(record)) continue;
        const auto artist = record.value("artist").toString();
        out.append(QVariantMap{{"artist", artist},
            {"manifest", m_library->hdArtistArtworkEnabled(artist) ? m_library->hdArtistArtwork(artist) : QVariantMap{}}});
    }
    return out;
}

void SyncEngine::onHdArtistRepaired(const QString &serial, quint64 generation,
                                    const QString &artist, const QVariantMap &result) {
    if (!m_isSyncing || !m_forging || result.value("runToken").toString() != m_forgeRunToken
        || serial != m_sendDeviceSerial || generation != m_sendDeviceGeneration) return;
    const auto status = result.value("status").toString();
    const auto message = result.value("message").toString();
    if (result.value("reconnectRequired").toBool()) {
        // The worker closed the connection: the rest of this sync cannot run.
        m_cancelled = true;
        m_lastError = QStringLiteral("The picture repair stopped because the Zune's answer was lost. Reconnect the Zune; "
                                     "the next sync finishes the repair. %1").arg(message);
        emit syncStateChanged();
    }
    if (status == "notice") {
        m_hdArtworkWarnings.append(message);
        emit syncNotice(message);
        return;
    }
    auto row = result;
    row.insert("artist", artist);
    m_hdRepairResults.append(row);
    QString notice;
    if (status == "repaired")
        notice = QStringLiteral("%1: given a new artist entry for its pictures").arg(artist);
    else if (status == "refused")
        notice = QStringLiteral("%1: %2. Review this artist again.").arg(artist, message);
    else
        notice = QStringLiteral("%1: %2. The next sync finishes the picture repair.").arg(artist, message);
    if (status != "repaired") m_hdArtworkWarnings.append(notice);
    fprintf(stderr, "[sync] %s\n", qPrintable(notice));
    emit syncNotice(notice);
}
