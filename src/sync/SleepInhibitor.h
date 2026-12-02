#pragma once

#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QString>

// Keeps the computer awake while a sync runs: idle suspend would cut USB in
// the middle of a send. Asks logind for a "sleep:idle" block inhibitor
// (org.freedesktop.login1.Manager.Inhibit) and holds the descriptor it
// returns until release(); closing it ends the inhibitor. Without logind
// (no system bus, another init) it logs once and does nothing.
class SleepInhibitor : public QObject {
    Q_OBJECT

public:
    explicit SleepInhibitor(QObject *parent = nullptr);
    ~SleepInhibitor() override;

    // Both are idempotent. The D-Bus call is asynchronous: a release before
    // logind answers drops the descriptor as soon as it arrives.
    void acquire();
    void release();

    bool wanted() const { return m_wanted; }
    bool held() const { return m_fd.isValid(); }

signals:
    void heldChanged();

private:
    void unavailable(const QString &why);

    QDBusUnixFileDescriptor m_fd;
    quint64 m_request = 0;
    bool m_wanted = false;
    bool m_warned = false;
};
