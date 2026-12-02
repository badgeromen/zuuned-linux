#include "artwork/HdArtistArtDiscovery.h"
#include "artwork/HdArtistArtStore.h"
#include "library/MusicIdentityClient.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QImage>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QSemaphore>
#include <atomic>
#include <cstdio>
#include <cstdlib>

int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) { fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
bool wait(const std::function<bool()> &done) {
    QElapsedTimer t; t.start();
    while (!done() && t.elapsed() < 10000) { QCoreApplication::processEvents(); QThread::msleep(2); }
    return done();
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    if (argc >= 3 && QString::fromLocal8Bit(argv[1]) == "--live") {
        HdArtistArtDiscovery service(temporary.path());
        int completed = 0;
        QObject::connect(&service, &HdArtistArtDiscovery::finished,
            [&](const QString &artist, const QVariantMap &manifest, const QString &status) {
                const auto background = manifest.value("background").toMap();
                printf("HD discovery %s: %s, background=%dx%d/%lld bytes, gallery=%lld, provenance=%lld\n",
                    qPrintable(artist), qPrintable(status), background.value("width").toInt(),
                    background.value("height").toInt(), background.value("bytes").toLongLong(),
                    static_cast<long long>(manifest.value("gallery").toList().size()),
                    static_cast<long long>(manifest.value("provenance").toList().size()));
                fflush(stdout); ++completed;
            });
        for (int i = 2; i < argc; ++i) {
            auto fields = QString::fromLocal8Bit(argv[i]).split('|');
            const auto name = fields.takeFirst();
            service.request(name, {{"_libraryAlbums", fields}});
        }
        QElapsedTimer timeout; timeout.start();
        while (completed < argc - 2 && timeout.elapsed() < 600000) {
            QCoreApplication::processEvents(); QThread::msleep(10);
        }
        return completed == argc - 2 ? 0 : 1;
    }
    check(temporary.isValid(), "isolated profile");
    QImage image(600, 400, QImage::Format_RGB32); image.fill(Qt::darkCyan);
    QByteArray jpeg; QBuffer buffer(&jpeg); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "JPEG");
    const QVariantMap identity{{"provider", "musicbrainz"}, {"providerId", "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"}};
    const QVariantMap answer{{"status", "ready"}, {"identity", identity},
        {"backgroundUrls", QStringList{"https://fixture.test/bad", "https://fixture.test/background"}},
        {"thumbnailUrls", QStringList{"https://fixture.test/portrait"}},
        {"galleryUrls", QStringList{"https://fixture.test/background", "https://fixture.test/duplicate"}}};
    std::atomic_int resolves{0}, downloads{0};
    auto resolve = [&](const QString &, const QVariantMap &) { ++resolves; return answer; };
    auto download = [&](const QUrl &url) { ++downloads; return url.path() == "/bad" ? QByteArray("bad image") : jpeg; };
    QVariantMap manifest;
    QString status;
    {
        HdArtistArtDiscovery service(temporary.path(), resolve, download);
        check(service.status("Fixture Artist") == "idle", "untouched preview reports idle");
        int finished = 0;
        QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
            manifest = set; status = state; ++finished;
        });
        service.request("Fixture Artist", identity);
        check(service.status("Fixture Artist") == "discovering", "admitted preview reports discovering before publication");
        service.request("Fixture Artist", identity);
        check(wait([&] { return finished == 1; }), "serialized discovery completes");
        check(status == "ready" && !manifest.isEmpty(), "valid fallback background prepares set");
        check(service.status("Fixture Artist") == "ready", "published preview reports ready");
        check(resolves == 1, "duplicate requests coalesce");
        check(manifest.value("automatic").toBool(), "automatic provenance flagged");
        check(manifest.value("providerIdentity").toMap() == identity, "resolved identity retained");
        check(manifest.value("gallery").toList().size() == 1, "identical gallery sources deduplicated");
        QString error;
        check(!HdArtistArtStore::readSnapshot(manifest, &error).isEmpty(), "prepared snapshot validates hashes and geometry");
        const int count = resolves;
        service.request("Fixture Artist", identity);
        check(finished == 2 && resolves == count, "warm cache avoids provider");
    }
    const auto original = manifest;
    {
        HdArtistArtDiscovery service(temporary.path(), [&](const auto &, const auto &) {
            ++resolves; return QVariantMap{{"status", "providerUnavailable"}};
        }, [&](const auto &) { ++downloads; return QByteArray(); });
        bool finished = false;
        QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
            manifest = set; status = state; finished = true;
        });
        const int count = resolves;
        service.request("Fixture Artist", identity);
        check(wait([&] { return finished; }), "new session reads cache");
        check(status == "ready" && QJsonDocument::fromVariant(manifest) == QJsonDocument::fromVariant(original) && resolves == count, "offline restart preserves exact revision without requests");
    }
    {
        HdArtistArtDiscovery service(temporary.path(), resolve, download);
        bool finished = false;
        QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { manifest = set; finished = true; });
        auto context = identity; context["_libraryAlbums"] = QStringList{"new album"};
        service.request("Fixture Artist", context);
        check(wait([&] { return finished; }), "new library evidence reevaluates identity");
        check(manifest.value("catalogGuid") == original.value("catalogGuid"), "unchanged provider identity preserves device catalog ID");
        check(manifest.value("setId") == original.value("setId"), "unchanged provider identity preserves set ID");
        // Downloads land in fresh temporary paths every time; the HD asks
        // again for picture IDs it knows, so they must not follow the path.
        check(manifest.value("thumbnail").toMap().value("id") == original.value("thumbnail").toMap().value("id")
              && manifest.value("gallery").toList().value(0).toMap().value("id")
                 == original.value("gallery").toList().value(0).toMap().value("id")
              && manifest.value("galleryIds").toStringList() == QStringList{
                     original.value("gallery").toList().value(0).toMap().value("id").toString()},
              "rediscovery keeps the thumbnail and gallery picture IDs");
    }
    {
        // A corrected match fills the same catalog and picture slots.
        HdArtistArtDiscovery service(temporary.path(), [&](const auto &, const auto &) {
            ++resolves; auto other = answer;
            other["identity"] = QVariantMap{{"provider", "musicbrainz"}, {"providerId", "ffffffff-bbbb-cccc-dddd-eeeeeeeeeeee"}};
            return other;
        }, download);
        bool finished = false;
        QVariantMap corrected;
        QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { corrected = set; finished = true; });
        auto context = identity; context["providerId"] = "ffffffff-bbbb-cccc-dddd-eeeeeeeeeeee";
        service.request("Fixture Artist", context);
        check(wait([&] { return finished; }) && !corrected.isEmpty(), "changed identity prepares a new revision");
        check(corrected.value("catalogGuid") == original.value("catalogGuid")
              && corrected.value("thumbnail").toMap().value("id") == original.value("thumbnail").toMap().value("id")
              && corrected.value("gallery").toList().value(0).toMap().value("id")
                 == original.value("gallery").toList().value(0).toMap().value("id"),
              "a changed provider identity keeps the catalog and picture slot IDs");
        check(corrected.value("providerIdentity").toMap().value("providerId") == "ffffffff-bbbb-cccc-dddd-eeeeeeeeeeee",
              "the corrected identity is recorded");
    }
    {
        QSemaphore entered, release;
        HdArtistArtDiscovery service(temporary.path() + "/stale", [&](const auto &, const auto &) {
            entered.release(); release.acquire(); return answer;
        }, download);
        int finished = 0;
        QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &, const auto &) { ++finished; });
        service.request("Changed", identity);
        check(entered.tryAcquire(1, 5000), "worker running before manual change");
        const int beforeDownloads = downloads;
        service.invalidate("Changed"); release.release();
        check(QThreadPool::globalInstance()->waitForDone(10000), "invalidated worker finishes");
        QCoreApplication::processEvents();
        check(finished == 0 && service.cached("Changed").isEmpty(), "late result cannot publish over manual invalidation");
        check(downloads == beforeDownloads, "invalidation during provider lookup prevents every subsequent image fetch");
        check(QDir(temporary.path() + "/stale/indexes").entryList(QDir::Files).isEmpty(), "invalidated result cannot publish immutable cache index");
    }
    {
        QSemaphore entered, release;
        std::atomic_int calls{0};
        auto service = std::make_unique<HdArtistArtDiscovery>(temporary.path() + "/destroy", resolve,
            [&](const QUrl &) { ++calls; entered.release(); release.acquire(); return jpeg; });
        service->request("Destroy during download", identity);
        check(entered.tryAcquire(1, 5000), "download active before service teardown");
        service.reset();
        release.release();
        check(QThreadPool::globalInstance()->waitForDone(1000), "cancelled worker drains promptly when active transport returns");
        QCoreApplication::processEvents();
        check(calls == 1, "service destruction prevents next download");
        check(!QDir(temporary.path() + "/destroy/sets").exists()
            && QDir(temporary.path() + "/destroy/indexes").entryList(QDir::Files).isEmpty(),
            "service destruction prevents image preparation and cache publication");
    }
    {
        HdArtistArtDiscovery service(temporary.path() + "/pause", resolve, download);
        bool finished = false;
        QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &, const auto &) { finished = true; });
        service.setPaused(true); const int count = resolves;
        service.request("Paused", identity); QCoreApplication::processEvents();
        check(resolves == count && !finished, "customization pause defers requests");
        service.setPaused(false);
        check(wait([&] { return finished; }), "resume drains queued discovery");
    }
    {
        HdArtistArtDiscovery service(temporary.path() + "/priority", resolve, download);
        QStringList completed;
        QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const QString &name, const auto &, const auto &) { completed.append(name); });
        service.setPaused(true);
        service.request("Background A", identity, false);
        service.request("Queued artist", identity, false);
        service.request("Background B", identity, false);
        service.request("Queued artist", identity, true);
        service.setPaused(false);
        check(wait([&] { return completed.size() == 3; }), "priority queue drains once per artist");
        check(completed.first() == "Queued artist", "admitted sync artist promoted ahead of background prefetch");
    }
    {
        for (const auto *failure : {"needsMatch", "noArtwork", "providerUnavailable"}) {
            std::atomic_int attempts{0};
            HdArtistArtDiscovery service(temporary.path() + "/retry-" + failure,
                [&](const QString &, const QVariantMap &) {
                    return ++attempts == 1 ? QVariantMap{{"status", failure}} : answer;
                }, download);
            int completed = 0;
            QObject::connect(&service, &HdArtistArtDiscovery::finished,
                [&](const auto &, const auto &, const auto &) { ++completed; });
            service.request("Retry fixture", identity);
            check(wait([&] { return completed == 1; }) && service.status("Retry fixture") == failure,
                "provider failure remains visible to preview");
            service.request("Retry fixture", identity);
            check(completed == 2 && attempts == 1, "automatic retry respects failure cooldown");
            service.request("Retry fixture", identity, true, true);
            service.request("Retry fixture", identity, true, true);
            check(wait([&] { return completed == 3; }) && attempts == 2
                && service.status("Retry fixture") == "ready",
                "explicit retry bypasses completed failure and coalesces while pending");
            const auto revision = service.cached("Retry fixture").value("revision");
            service.request("Retry fixture", identity, true, true);
            check(completed == 4 && attempts == 2
                && service.cached("Retry fixture").value("revision") == revision,
                "explicit retry preserves a valid warm cache");
        }
    }
    {
        const auto localPath = temporary.path() + "/library-portrait.jpg";
        auto writePortrait = [&](const QByteArray &bytes) {
            QFile file(localPath);
            check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "fixture portrait saved");
        };
        auto portraitContext = [&] {
            const QFileInfo info(localPath);
            return QVariantMap{{"_localArtistPortrait", localPath},
                {"_localArtistPortraitRevision", QString::number(info.size()) + ':'
                    + QString::number(info.lastModified().toMSecsSinceEpoch())}};
        };
        writePortrait(jpeg);
        for (const auto *failure : {"needsMatch", "noArtwork", "providerUnavailable"}) {
            std::atomic_int calls{0};
            HdArtistArtDiscovery service(temporary.path() + "/portrait-" + failure,
                [&](const auto &, const auto &) { return QVariantMap{{"status", failure}}; },
                [&](const auto &) { ++calls; return QByteArray(); });
            bool completed = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; completed = true;
            });
            service.request("Unmatched library artist", portraitContext());
            check(wait([&] { return completed; }) && status == "ready", "library portrait remains usable when provider fails");
            check(manifest.value("fallbackSource") == "libraryArtistImage" && manifest.value("discoveryStatus") == failure,
                "fallback retains upstream failure without claiming a provider match");
            check(manifest.value("providerIdentity").toMap().isEmpty() && manifest.value("biography").toString().isEmpty(),
                "local portrait fabricates neither provider identity nor biography");
            QString error;
            check(!HdArtistArtStore::readSnapshot(manifest, &error).isEmpty() && calls == 0,
                "fallback prepares valid HD snapshot without remote image downloads");
            const auto fallbackOriginal = manifest;
            completed = false;
            QImage replacement(300, 700, QImage::Format_RGB32); replacement.fill(Qt::darkRed);
            QByteArray replacementJpeg; QBuffer output(&replacementJpeg); output.open(QIODevice::WriteOnly); replacement.save(&output, "JPEG");
            const auto priorContext = portraitContext();
            writePortrait(replacementJpeg);
            const auto newContext = portraitContext();
            check(HdArtistArtDiscovery::fingerprint("Unmatched library artist", priorContext)
                  != HdArtistArtDiscovery::fingerprint("Unmatched library artist", newContext),
                "local portrait replacement invalidates discovery fingerprint");
            service.request("Unmatched library artist", newContext);
            check(wait([&] { return completed; }) && manifest.value("background").toMap().value("sourceHash")
                != fallbackOriginal.value("background").toMap().value("sourceHash"), "replacement portrait produces fresh immutable snapshot");
            check(manifest.value("catalogGuid") == fallbackOriginal.value("catalogGuid")
                && manifest.value("setId") == fallbackOriginal.value("setId"), "local replacement preserves stable catalog and set identity");
            QFile originalFile(fallbackOriginal.value("background").toMap().value("original").toString());
            check(originalFile.open(QIODevice::ReadOnly) && originalFile.readAll() == jpeg,
                "replacement preserves original immutable portrait bytes");
            writePortrait(jpeg);
        }
        {
            // An outage after a provider set: the portrait fallback keeps the
            // catalog and thumbnail ID, and keeps the gallery slot IDs for the
            // next provider set although it has no gallery itself.
            QVariantMap providerSet, fallbackSet;
            bool done = false;
            {
                HdArtistArtDiscovery service(temporary.path() + "/outage", resolve, download);
                QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { providerSet = set; done = true; });
                service.request("Outage artist", portraitContext());
                check(wait([&] { return done; }) && providerSet.value("gallery").toList().size() == 1,
                      "provider set prepared before the outage");
            }
            done = false;
            {
                HdArtistArtDiscovery service(temporary.path() + "/outage",
                    [&](const auto &, const auto &) { return QVariantMap{{"status", "providerUnavailable"}}; },
                    [&](const auto &) { return QByteArray(); });
                QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { fallbackSet = set; done = true; });
                auto context = portraitContext(); context["_libraryAlbums"] = QStringList{"another album"};
                service.request("Outage artist", context);
                check(wait([&] { return done; }) && fallbackSet.value("fallbackSource") == "libraryArtistImage",
                      "an outage with changed library evidence falls back to the portrait");
            }
            check(fallbackSet.value("catalogGuid") == providerSet.value("catalogGuid")
                  && fallbackSet.value("thumbnail").toMap().value("id") == providerSet.value("thumbnail").toMap().value("id")
                  && fallbackSet.value("gallery").toList().isEmpty()
                  && !providerSet.value("galleryIds").toStringList().isEmpty()
                  && fallbackSet.value("galleryIds").toStringList() == providerSet.value("galleryIds").toStringList(),
                  "the portrait fallback keeps the catalog, thumbnail and gallery slot IDs");
        }
        {
            int finished = 0;
            std::atomic_int attempts{0};
            HdArtistArtDiscovery service(temporary.path() + "/portrait-explicit-retry",
                [&](const auto &, const auto &) { return ++attempts == 1 ? QVariantMap{{"status", "needsMatch"}} : answer; }, download);
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; ++finished;
            });
            const auto context = portraitContext();
            service.request("Fallback retry", context);
            check(wait([&] { return finished == 1; }) && manifest.value("fallbackSource") == "libraryArtistImage", "initial failed lookup uses portrait");
            service.request("Fallback retry", context);
            check(finished == 2 && attempts == 1, "normal sync reuses ready local fallback without repeated lookup");
            service.request("Fallback retry", context, true, true);
            check(wait([&] { return finished == 3; }) && attempts == 2 && !manifest.contains("fallbackSource")
                && manifest.value("providerIdentity").toMap() == identity,
                "explicit search bypasses fallback cache and upgrades to matched provider images");
        }
        {
            HdArtistArtDiscovery service(temporary.path() + "/portrait-provider-precedence", resolve, download);
            bool finished = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { manifest = set; finished = true; });
            auto context = portraitContext(); context["_localArtistPortraitRevision"] = "deliberately stale";
            service.request("Provider first", context);
            check(wait([&] { return finished; }) && !manifest.isEmpty() && !manifest.contains("fallbackSource"),
                "usable provider images win even when local portrait is stale");
        }
        {
            HdArtistArtDiscovery service(temporary.path() + "/portrait-download-failure", resolve,
                [&](const auto &) { return QByteArray("not an image"); });
            bool finished = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { manifest = set; finished = true; });
            service.request("Download fallback", portraitContext());
            check(wait([&] { return finished; }) && manifest.value("fallbackSource") == "libraryArtistImage"
                && manifest.value("providerIdentity").toMap() == identity
                && manifest.value("discoveryStatus") == "providerUnavailable",
                "all failed provider downloads retain verified identity and use local portrait");
        }
        {
            HdArtistArtDiscovery service(temporary.path() + "/portrait-rejection",
                [&](const auto &, const auto &) { return QVariantMap{{"status", "needsMatch"}}; }, download);
            int completed = 0;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; ++completed;
            });
            auto oldContext = portraitContext();
            writePortrait(QByteArray("corrupt image"));
            service.request("Corrupt", portraitContext());
            check(wait([&] { return completed == 1; }) && manifest.isEmpty() && status == "needsMatch", "corrupt local portrait retains original unresolved status");
            service.request("Changed after admission", oldContext);
            check(wait([&] { return completed == 2; }) && manifest.isEmpty(), "stale local revision cannot publish changed source");
            service.request("Missing", {});
            check(wait([&] { return completed == 3; }) && manifest.isEmpty() && status == "needsMatch", "no local portrait preserves original failure");
            writePortrait(jpeg);
            const auto link = temporary.path() + "/portrait-link.jpg";
            check(QFile::link(localPath, link), "local symlink fixture");
            auto linkContext = portraitContext(); linkContext["_localArtistPortrait"] = link;
            service.request("Symlink", linkContext);
            check(wait([&] { return completed == 4; }) && manifest.isEmpty(), "symlink is not accepted as a trusted local portrait");
        }
    }
    {
        // No provider pictures and no portrait: the first album's cover (user
        // decision, October 27), only for artists the providers do not know.
        const auto coverPath = temporary.path() + "/first-album.jpg";
        QImage coverImage(400, 400, QImage::Format_RGB32); coverImage.fill(Qt::darkMagenta);
        QByteArray coverJpeg; QBuffer coverBuffer(&coverJpeg); coverBuffer.open(QIODevice::WriteOnly); coverImage.save(&coverBuffer, "JPEG");
        auto writeCover = [&](const QByteArray &bytes) {
            QFile file(coverPath);
            check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "fixture cover saved");
        };
        auto libraryCover = [&] {
            const QFileInfo info(coverPath);
            return QVariantMap{{"_albumCover", coverPath},
                {"_albumCoverRevision", QString::number(info.size()) + ':' + QString::number(info.lastModified().toMSecsSinceEpoch())},
                {"_albumCoverAlbum", "First Album"}, {"_albumCoverFrom", "library"}};
        };
        auto zuneCover = [&](const QByteArray &bytes) {
            return QVariantMap{{"_albumCover", coverPath},
                {"_albumCoverRevision", "sha256:" + QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
                {"_albumCoverAlbum", "First Album"}, {"_albumCoverFrom", "zune"}};
        };
        writeCover(coverJpeg);
        check(HdArtistArtDiscovery::fingerprint("Cover artist", {}) == HdArtistArtDiscovery::fingerprint("Cover artist", libraryCover()),
              "the album cover stays out of the discovery key");
        for (const auto *failure : {"needsMatch", "noArtwork"}) {
            HdArtistArtDiscovery service(temporary.path() + "/cover-" + failure,
                [&](const auto &, const auto &) { return QVariantMap{{"status", failure}}; },
                [&](const auto &) { return QByteArray(); });
            bool done = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; done = true;
            });
            service.request("Cover artist", libraryCover());
            QString error;
            check(wait([&] { return done; }) && status == "ready" && manifest.value("fallbackSource") == "albumCover"
                  && manifest.value("discoveryStatus") == failure && manifest.value("albumCoverAlbum") == "First Album"
                  && manifest.value("albumCoverFrom") == "library"
                  && manifest.value("albumCoverRevision") == libraryCover().value("_albumCoverRevision")
                  && !HdArtistArtStore::readSnapshot(manifest, &error).isEmpty(),
                  "an artist the providers do not know gets its first album's cover");
            check(manifest.value("provenance").toList().value(0).toMap().value("source") == "albumCover"
                  && manifest.value("providerIdentity").toMap().isEmpty() && manifest.value("biography").toString().isEmpty(),
                  "a cover set claims no provider match and no biography");
        }
        {
            // An outage is not "unknown": a real artist waits for its pictures.
            HdArtistArtDiscovery service(temporary.path() + "/cover-outage",
                [&](const auto &, const auto &) { return QVariantMap{{"status", "providerUnavailable"}}; },
                [&](const auto &) { return QByteArray(); });
            bool done = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; done = true;
            });
            service.request("Outage cover artist", libraryCover());
            check(wait([&] { return done; }) && manifest.isEmpty() && status == "providerUnavailable",
                  "a provider outage never falls back to the album cover");
        }
        {
            // Recognized artist whose downloads all fail: not unknown either.
            HdArtistArtDiscovery service(temporary.path() + "/cover-downloads", resolve,
                [&](const auto &) { return QByteArray("not an image"); });
            bool done = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; done = true;
            });
            service.request("Known cover artist", libraryCover());
            check(wait([&] { return done; }) && manifest.isEmpty(), "a recognized artist never gets the album cover");
        }
        {
            HdArtistArtDiscovery service(temporary.path() + "/cover-provider", resolve, download);
            bool done = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { manifest = set; done = true; });
            service.request("Provider cover artist", libraryCover());
            check(wait([&] { return done; }) && !manifest.contains("fallbackSource") && manifest.value("gallery").toList().size() == 1,
                  "provider pictures win over the album cover");
        }
        {
            auto withPortrait = libraryCover();
            const auto portraitPath = temporary.path() + "/library-portrait.jpg";
            const QFileInfo info(portraitPath);
            withPortrait["_localArtistPortrait"] = portraitPath;
            withPortrait["_localArtistPortraitRevision"] = QString::number(info.size()) + ':' + QString::number(info.lastModified().toMSecsSinceEpoch());
            HdArtistArtDiscovery service(temporary.path() + "/cover-portrait",
                [&](const auto &, const auto &) { return QVariantMap{{"status", "needsMatch"}}; }, download);
            bool done = false;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { manifest = set; done = true; });
            service.request("Portrait cover artist", withPortrait);
            check(wait([&] { return done; }) && manifest.value("fallbackSource") == "libraryArtistImage",
                  "the user's library portrait wins over the album cover");
        }
        {
            // A cover read from the Zune is pinned by its content; the same
            // cover keeps the set, another cover makes a new one with the
            // same catalog, set and slot IDs.
            std::atomic_int attempts{0};
            HdArtistArtDiscovery service(temporary.path() + "/cover-zune",
                [&](const auto &, const auto &) { ++attempts; return QVariantMap{{"status", "needsMatch"}}; },
                [&](const auto &) { return QByteArray(); });
            int finished = 0;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; ++finished;
            });
            service.request("Zune only artist", zuneCover(coverJpeg));
            check(wait([&] { return finished == 1; }) && manifest.value("albumCoverFrom") == "zune", "a cover from the Zune makes a set");
            const auto first = manifest;
            service.request("Zune only artist", zuneCover(coverJpeg));
            check(finished == 2 && manifest.value("revision") == first.value("revision") && attempts == 1,
                  "the same cover keeps the set without another lookup");
            service.request("Zune only artist", {});
            check(finished == 3 && manifest.value("revision") == first.value("revision"),
                  "a lookup without a cover keeps the cover set");
            QImage other(400, 400, QImage::Format_RGB32); other.fill(Qt::darkYellow);
            QByteArray otherJpeg; QBuffer otherBuffer(&otherJpeg); otherBuffer.open(QIODevice::WriteOnly); other.save(&otherBuffer, "JPEG");
            writeCover(otherJpeg);
            service.request("Zune only artist", zuneCover(otherJpeg));
            check(wait([&] { return finished == 4; }) && manifest.value("revision") != first.value("revision")
                  && manifest.value("catalogGuid") == first.value("catalogGuid") && manifest.value("setId") == first.value("setId")
                  && manifest.value("thumbnail").toMap().value("id") == first.value("thumbnail").toMap().value("id"),
                  "another cover makes a new set with the same IDs");
            service.request("Zune only artist", zuneCover(coverJpeg));
            check(wait([&] { return finished == 5; }) && manifest.isEmpty(),
                  "a cover whose content is not the one named is refused");
        }
        {
            // A failure decided before the cover was known does not wait out
            // the retry delay once the cover arrives.
            HdArtistArtDiscovery service(temporary.path() + "/cover-late",
                [&](const auto &, const auto &) { return QVariantMap{{"status", "noArtwork"}}; },
                [&](const auto &) { return QByteArray(); });
            int finished = 0;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &state) {
                manifest = set; status = state; ++finished;
            });
            writeCover(coverJpeg);
            service.request("Late cover artist", {});
            check(wait([&] { return finished == 1; }) && manifest.isEmpty() && status == "noArtwork", "no cover yet: no set");
            service.request("Late cover artist", {});
            check(finished == 2 && manifest.isEmpty(), "the failure waits out its retry delay");
            service.request("Late cover artist", zuneCover(coverJpeg));
            check(wait([&] { return finished == 3; }) && manifest.value("fallbackSource") == "albumCover",
                  "a cover arriving after the failure makes the set at once");
        }
        {
            HdArtistArtDiscovery service(temporary.path() + "/cover-retry",
                [&](const auto &, const auto &) { return QVariantMap{{"status", "needsMatch"}}; }, download);
            int finished = 0;
            QObject::connect(&service, &HdArtistArtDiscovery::finished, [&](const auto &, const auto &set, const auto &) { manifest = set; ++finished; });
            service.request("Retry cover artist", libraryCover());
            check(wait([&] { return finished == 1; }) && manifest.value("fallbackSource") == "albumCover", "cover set before an explicit search");
            const auto before = manifest.value("revision");
            service.request("Retry cover artist", libraryCover(), true, true);
            check(wait([&] { return finished == 2; }) && manifest.value("revision") != before,
                  "an explicit search looks the artist up again");
        }
    }
    {
        const QString mbid = identity.value("providerId").toString();
        MusicIdentityClient client([&](const QUrl &url, bool) {
            ArtworkHttp::Response response; response.status = 200;
            if (url.host() == "musicbrainz.org") response.body = QJsonDocument::fromVariant(
                QVariantMap{{"id", mbid}, {"name", "Fixture Artist"}}).toJson();
            else response.body = QJsonDocument::fromVariant(QVariantMap{{"mbid_id", mbid},
                {"artistthumb", QVariantList{}}, {"artistbackground", QVariantList{
                    QVariantMap{{"id", "100"}, {"url", "https://fixture.test/background"}, {"copyright", "Photographer"}}}}}).toJson();
            return response;
        }, temporary.path() + "/provider");
        const auto result = client.hdArtistArtwork("Fixture Artist", identity);
        check(result.value("status") == "ready", "background-only provider works without portrait");
        check(result.value("backgroundUrls").toStringList().size() == 1, "artistbackground field supported");
        check(result.value("provenance").toList().first().toMap().value("copyright") == "Photographer", "provider attribution retained");
    }
    printf("%d HD discovery checks passed\n", checks);
}
