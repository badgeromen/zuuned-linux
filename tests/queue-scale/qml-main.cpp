// Runs the production DevicePanel queue tab against the real queue models
// (QueueDisplayModel + SyncQueueModel) with QML stub services.
#include "QueueDisplayModel.h"
#include "SyncQueueModel.h"

#include <QQmlContext>
#include <QQmlEngine>
#include <QtQml/qqml.h>
#include <QtQuickTest/quicktest.h>

// The queue the stub SyncEngine hands to the panel, plus test helpers.
class QueueFixture : public QObject {
    Q_OBJECT
    Q_PROPERTY(SyncQueueModel *model READ model CONSTANT)
public:
    SyncQueueModel *model() { return &m_queue; }
    // `songs` tracks across `albums` albums, track order within each.
    Q_INVOKABLE void fill(int songs, int albums) {
        m_queue.beginBatch();
        for (int i = 0; i < songs; ++i) {
            const int album = i * albums / songs;
            m_queue.addTrack(QStringLiteral("/music/a%1/t%2.flac").arg(album).arg(i),
                             QStringLiteral("Song %1").arg(i), QStringLiteral("Artist %1").arg(album),
                             QString(), QStringLiteral("Album %1").arg(album), QStringLiteral("Genre"),
                             1 + i % 13, 1000, i, 4000000, 1, 2001);
        }
        m_queue.endBatch();
    }
    Q_INVOKABLE void clear() { m_queue.clearQueue(); }
    Q_INVOKABLE QString entryId(int row) const { return m_queue.entries().value(row).entryId; }
    Q_INVOKABLE void setStatus(int row, const QString &status) {
        m_queue.setStatus(entryId(row), status);
    }
    Q_INVOKABLE void removeEntry(const QString &id) { m_queue.removeEntry(id); }
private:
    SyncQueueModel m_queue;
};

class Setup : public QObject {
    Q_OBJECT
public slots:
    void qmlEngineAvailable(QQmlEngine *engine) {
        engine->rootContext()->setContextProperty(QStringLiteral("queueFixture"), &m_fixture);
    }
private:
    QueueFixture m_fixture;
};

int main(int argc, char **argv) {
    qmlRegisterType<QueueDisplayModel>("Zuuned", 1, 0, "QueueDisplayModel");
    qmlRegisterUncreatableType<SyncQueueModel>("Zuuned", 1, 0, "SyncQueueModel",
                                              QStringLiteral("owned by the sync engine"));
    QTEST_SET_MAIN_SOURCE_PATH
    Setup setup;
    return quick_test_main_with_setup(argc, argv, "queue-panel", nullptr, &setup);
}

#include "qml-main.moc"
