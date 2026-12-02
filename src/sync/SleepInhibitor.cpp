#include "SleepInhibitor.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <cstdio>

SleepInhibitor::SleepInhibitor(QObject *parent) : QObject(parent) {}

SleepInhibitor::~SleepInhibitor() = default;   // the descriptor closes with m_fd

void SleepInhibitor::unavailable(const QString &why) {
    if (m_warned) return;
    m_warned = true;
    std::fprintf(stderr, "[sync] cannot keep the computer awake during syncs (%s); "
                         "turn off automatic suspend for long syncs\n", qUtf8Printable(why));
}

void SleepInhibitor::acquire() {
    if (m_wanted) return;
    m_wanted = true;
    const quint64 request = ++m_request;
    // Test fixtures (and people who manage power themselves) opt out.
    if (qEnvironmentVariable("ZUUNED_SLEEP_INHIBIT") == QLatin1String("off")) return;
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        unavailable(QStringLiteral("no system bus"));
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
    call << QStringLiteral("sleep:idle") << QStringLiteral("Zuuned")
         << QStringLiteral("Syncing your Zune") << QStringLiteral("block");
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, request] {
        watcher->deleteLater();
        QDBusPendingReply<QDBusUnixFileDescriptor> reply = *watcher;
        if (reply.isError()) {
            unavailable(reply.error().message());
            return;
        }
        // Released (or asked again) meanwhile: the reply's descriptor closes here.
        if (!m_wanted || request != m_request) return;
        m_fd = reply.value();
        if (!m_fd.isValid()) {
            unavailable(QStringLiteral("logind returned no descriptor"));
            return;
        }
        std::fprintf(stderr, "[sync] keeping the computer awake until the sync ends\n");
        emit heldChanged();
    });
}

void SleepInhibitor::release() {
    if (!m_wanted) return;
    m_wanted = false;
    ++m_request;
    if (m_fd.isValid()) {
        m_fd = QDBusUnixFileDescriptor();   // closing our copy ends the inhibitor
        std::fprintf(stderr, "[sync] the computer may sleep again\n");
        emit heldChanged();
    }
}
