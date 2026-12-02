#include "UpdateRelaunch.h"

#include "UpdateLogic.h"

#include <QFileInfo>
#include <QProcessEnvironment>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <spawn.h>
#include <string>
#include <unistd.h>
#include <vector>

// posix_spawn_file_actions_addclosefrom_np arrived in glibc 2.34.
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 34))
#define ZUUNED_SPAWN_CLOSEFROM 1
#endif

namespace Zuuned::Update {
namespace {
std::mutex g_mutex;
QString g_target;

#ifndef ZUUNED_SPAWN_CLOSEFROM
// Without posix_spawn_file_actions_addclosefrom_np. This process is about to
// exit, so changing its own descriptors' flags costs nothing.
void markDescriptorsCloseOnExec() {
    DIR *dir = ::opendir("/proc/self/fd");
    if (!dir)
        return;
    const int own = ::dirfd(dir);
    while (const dirent *entry = ::readdir(dir)) {
        char *end = nullptr;
        const long fd = std::strtol(entry->d_name, &end, 10);
        if (end == entry->d_name || *end != '\0' || fd <= STDERR_FILENO || fd == own)
            continue;
        const int flags = ::fcntl(int(fd), F_GETFD);
        if (flags >= 0)
            ::fcntl(int(fd), F_SETFD, flags | FD_CLOEXEC);
    }
    ::closedir(dir);
}
#endif
} // namespace

void setRelaunchTarget(const QString &appImagePath) {
    std::lock_guard lock(g_mutex);
    g_target = appImagePath;
}

QString relaunchTarget() {
    std::lock_guard lock(g_mutex);
    return g_target;
}

bool relaunchIfRequested(int stderrFd) {
    const QString target = relaunchTarget();
    if (target.isEmpty())
        return false;
    const QFileInfo info(target);
    if (!info.isFile() || !info.isExecutable()) {
        std::fprintf(stderr, "[update] not restarting: %s is not an executable file\n",
                     qUtf8Printable(target));
        return false;
    }
    const QStringList env = relaunchEnvironment(QProcessEnvironment::systemEnvironment().toStringList(),
                                                qEnvironmentVariable("APPDIR"));
    std::vector<std::string> envStorage;
    envStorage.reserve(size_t(env.size()));
    for (const QString &entry : env)
        envStorage.push_back(entry.toStdString());
    std::vector<char *> envp;
    for (auto &entry : envStorage)
        envp.push_back(entry.data());
    envp.push_back(nullptr);
    std::string path = target.toStdString();
    char *argv[] = {path.data(), nullptr};

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    // While the session log captures, fd 2 is its pipe: hand on the stderr
    // this process started with instead.
    if (stderrFd >= 0 && stderrFd != STDERR_FILENO)
        posix_spawn_file_actions_adddup2(&actions, stderrFd, STDERR_FILENO);
#ifdef ZUUNED_SPAWN_CLOSEFROM
    posix_spawn_file_actions_addclosefrom_np(&actions, STDERR_FILENO + 1);
#else
    markDescriptorsCloseOnExec();
#endif
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    // Its own session: the new Zuuned outlives this process and any terminal.
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, path.c_str(), &actions, &attr, argv, envp.data());
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) {
        std::fprintf(stderr, "[update] could not start the updated Zuuned: %s\n", std::strerror(rc));
        return false;
    }
    std::fprintf(stderr, "[update] started the updated Zuuned (pid %d)\n", int(pid));
    return true;
}

} // namespace Zuuned::Update
