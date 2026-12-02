#include "artwork/HdArtistArtStore.h"
#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QDir>
#include <iostream>
static int checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::cerr << "FAIL line " << __LINE__ << ": " << #x << '\n'; return 1; } } while (0)
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    CHECK(temp.isValid());
    QImage source(900,600,QImage::Format_ARGB32); source.fill(QColor(30,90,140,100));
    QString input=temp.path()+"/original.png";
    CHECK(source.save(input));
    QFile original(input); CHECK(original.open(QIODevice::ReadOnly)); const auto originalBytes=original.readAll(); original.close();
    QString error;
    QVariantMap draft{{"background",input},{"biography",QStringLiteral("A band.\nUnicode: Björk 🎵")},{"gallery",QVariantList{input}}};
    auto first=HdArtistArtStore::prepare(temp.path()+"/store",draft,{},&error);
    CHECK(error.isEmpty()); CHECK(!first.isEmpty());
    CHECK(first.value("background").toMap().value("width")==480);
    CHECK(first.value("background").toMap().value("height")==480);
    CHECK(first.value("thumbnail").toMap().value("width")==160);
    CHECK(first.value("thumbnail").toMap().value("height")==120);
    CHECK(first.value("gallery").toList().size()==1);
    auto snap=HdArtistArtStore::readSnapshot(first,&error);
    CHECK(!snap.isEmpty()); CHECK(error.isEmpty());
    CHECK(snap.value("background").toMap().value("jpeg").toByteArray().size()>0);
    CHECK(original.open(QIODevice::ReadOnly)); CHECK(original.readAll()==originalBytes); original.close();
    // Moving/deleting sources cannot break the saved immutable snapshot.
    CHECK(QFile::remove(input)); CHECK(!HdArtistArtStore::readSnapshot(first,&error).isEmpty());
    QVariantMap repeat{{"expectedRevision",first.value("revision")},{"background",first.value("background").toMap().value("original")},
        {"thumbnail",first.value("thumbnail").toMap().value("original")}, {"gallery",QVariantList{first.value("gallery").toList().first().toMap().value("original")}}, {"biography","changed"}};
    auto next=HdArtistArtStore::prepare(temp.path()+"/store",repeat,first,&error);
    CHECK(!next.isEmpty()); CHECK(next.value("catalogGuid")==first.value("catalogGuid"));
    CHECK(next.value("revision")!=first.value("revision"));
    CHECK(next.value("background").toMap().value("id")==first.value("background").toMap().value("id"));
    CHECK(next.value("gallery").toList().first().toMap().value("id")==first.value("gallery").toList().first().toMap().value("id"));
    CHECK(HdArtistArtStore::prepare(temp.path()+"/store",repeat,next,&error).isEmpty()); CHECK(!error.isEmpty());
    auto invalid=repeat; invalid["gallery"]=QVariantList{input,input,input,input,input,input,input};
    CHECK(HdArtistArtStore::prepare(temp.path()+"/store",invalid,first,&error).isEmpty());
    invalid=repeat; invalid["biography"]=QString(4097,'x');
    CHECK(HdArtistArtStore::prepare(temp.path()+"/store",invalid,first,&error).isEmpty());
    invalid=repeat; invalid["biography"]=QString(QChar(0));
    CHECK(HdArtistArtStore::prepare(temp.path()+"/store",invalid,first,&error).isEmpty());
    invalid=repeat; invalid["background"]="https://example.test/art.jpg";
    CHECK(HdArtistArtStore::prepare(temp.path()+"/store",invalid,first,&error).isEmpty());
    invalid=repeat; invalid["gallery"]=QVariantList{repeat["background"],repeat["background"]};
    CHECK(HdArtistArtStore::prepare(temp.path()+"/store",invalid,first,&error).isEmpty());
    auto changed=first; auto bg=changed.value("background").toMap(); bg["jpegHash"]="bad"; changed["background"]=bg;
    CHECK(HdArtistArtStore::readSnapshot(changed,&error).isEmpty()); CHECK(!error.isEmpty());
    // Extreme aspect inputs must not allocate a KeepAspectRatioByExpanding giant.
    for(const auto size:{QSize(1,16384),QSize(16384,1)}) {
        QImage thin(size,QImage::Format_RGB32); thin.fill(Qt::red); CHECK(thin.save(input));
        auto set=HdArtistArtStore::prepare(temp.path()+"/store",{{"background",input}},{},&error);
        CHECK(!set.isEmpty()); CHECK(!HdArtistArtStore::readSnapshot(set,&error).isEmpty());
    }
    auto cleared=HdArtistArtStore::prepare(temp.path()+"/store",{{"expectedRevision",first.value("revision")} },first,&error);
    CHECK(cleared.isEmpty()); CHECK(error.isEmpty());
    CHECK(!HdArtistArtStore::readSnapshot(first,&error).isEmpty());

    // Picture IDs belong to their slot: the HD caches pictures by ID and asks
    // again for IDs it knows, so new bytes keep the slot's ID.
    const auto picture=[&](const QString &name, QColor color, QSize size) {
        QImage image(size,QImage::Format_RGB32); image.fill(color);
        const QString path=temp.path()+"/"+name+".png"; return image.save(path) ? path : QString();
    };
    const auto red=picture("red",QColor(200,40,40),QSize(800,600)), green=picture("green",QColor(40,200,40),QSize(640,480));
    const auto blue=picture("blue",QColor(40,40,200),QSize(700,700));
    CHECK(!red.isEmpty()&&!green.isEmpty()&&!blue.isEmpty());
    const auto galleryId=[](const QVariantMap &set, int i) { return set.value("gallery").toList().value(i).toMap().value("id").toString(); };
    const auto thumbId=[](const QVariantMap &set) { return set.value("thumbnail").toMap().value("id").toString(); };
    auto base=HdArtistArtStore::prepare(temp.path()+"/store",{{"background",red},{"thumbnail",green},{"gallery",QVariantList{red,green}}},{},&error);
    CHECK(!base.isEmpty()); CHECK(base.value("galleryIds").toStringList()==QStringList({galleryId(base,0),galleryId(base,1)}));
    auto swapped=HdArtistArtStore::prepare(temp.path()+"/store",{{"expectedRevision",base.value("revision")},{"background",red},
        {"thumbnail",blue},{"gallery",QVariantList{green,red}}},base,&error);
    CHECK(!swapped.isEmpty()); CHECK(thumbId(swapped)==thumbId(base));
    CHECK(galleryId(swapped,0)==galleryId(base,0)); CHECK(galleryId(swapped,1)==galleryId(base,1));
    CHECK(swapped.value("gallery").toList().first().toMap().value("jpegHash")==base.value("gallery").toList().last().toMap().value("jpegHash"));
    auto fewer=HdArtistArtStore::prepare(temp.path()+"/store",{{"expectedRevision",swapped.value("revision")},{"background",red},
        {"gallery",QVariantList{blue}}},swapped,&error);
    CHECK(!fewer.isEmpty()); CHECK(fewer.value("gallery").toList().size()==1);
    CHECK(fewer.value("galleryIds").toStringList()==base.value("galleryIds").toStringList());
    CHECK(!HdArtistArtStore::readSnapshot(fewer,&error).isEmpty());
    auto more=HdArtistArtStore::prepare(temp.path()+"/store",{{"expectedRevision",fewer.value("revision")},{"background",red},
        {"gallery",QVariantList{blue,green,red}}},fewer,&error);
    CHECK(!more.isEmpty()); CHECK(galleryId(more,0)==galleryId(base,0)); CHECK(galleryId(more,1)==galleryId(base,1));
    CHECK(!galleryId(more,2).isEmpty() && galleryId(more,2)!=galleryId(base,0) && galleryId(more,2)!=galleryId(base,1));
    CHECK(more.value("galleryIds").toStringList().size()==3);
    // A first manual set takes the automatic set's catalog and slot IDs.
    auto manual=HdArtistArtStore::prepare(temp.path()+"/manual",{{"background",green},{"gallery",QVariantList{blue}}},{},&error,more);
    CHECK(!manual.isEmpty()); CHECK(manual.value("catalogGuid")==more.value("catalogGuid"));
    CHECK(manual.value("background").toMap().value("id")==more.value("background").toMap().value("id"));
    CHECK(thumbId(manual)==thumbId(base)); CHECK(galleryId(manual,0)==galleryId(base,0));
    CHECK(manual.value("galleryIds").toStringList()==more.value("galleryIds").toStringList());
    // A saved revision being replaced wins over the identity source.
    auto again=HdArtistArtStore::prepare(temp.path()+"/manual",{{"expectedRevision",manual.value("revision")},{"background",green}},manual,&error,first);
    CHECK(!again.isEmpty()); CHECK(again.value("catalogGuid")==more.value("catalogGuid"));
    // A kept ID that collides or is malformed is replaced in place, so later
    // slots keep theirs and no ID is served twice.
    auto broken=more; auto thumb=broken.value("thumbnail").toMap(); thumb["id"]=galleryId(base,0); broken["thumbnail"]=thumb;
    auto slotIds=broken.value("galleryIds").toStringList(); slotIds[1]="not-a-uuid"; broken["galleryIds"]=slotIds;
    auto repaired=HdArtistArtStore::prepare(temp.path()+"/store",{{"expectedRevision",broken.value("revision")},{"background",red},
        {"gallery",QVariantList{blue,green,red}}},broken,&error);
    CHECK(!repaired.isEmpty()); CHECK(thumbId(repaired)==galleryId(base,0));
    CHECK(galleryId(repaired,0)!=galleryId(base,0)); CHECK(galleryId(repaired,2)==galleryId(more,2));
    CHECK(galleryId(repaired,1)!="not-a-uuid" && !HdArtistArtStore::readSnapshot(repaired,&error).isEmpty());
    std::cout << checks << " HD artist artwork checks passed\n";
}
