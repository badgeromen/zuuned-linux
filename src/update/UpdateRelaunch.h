#pragma once

#include <QString>

// Starting the installed update after this process has let go of
// everything: main() calls relaunchIfRequested() from a guard declared
// before QGuiApplication and the single-instance lock, so it runs after the
// window, the device thread, the engine and the lock are gone.
namespace Zuuned::Update {

void setRelaunchTarget(const QString &appImagePath); // empty clears
QString relaunchTarget();
// Spawns the target (new session, cleaned environment) if one is set.
// The new process gets this one's stdin and stdout, `stderrFd` as its
// stderr (-1 keeps this process's fd 2) and no other descriptor: an
// AppImage's mount lives as long as anything holds its runtime's pipe, and
// the session log's capture pipe has no reader once this process exits.
// Returns true when a process was started.
bool relaunchIfRequested(int stderrFd = -1);

} // namespace Zuuned::Update
