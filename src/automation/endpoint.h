#pragma once
#include <QString>
namespace cad {
// Darwin limits sockaddr_un.sun_path to 104 bytes. A per-user TMPDIR
// (especially on CI) plus a random endpoint name can exceed this limit.
// Keep the random name and QLocalServer::UserAccessOption on all hosts.
inline QString localEndpoint(const QString &name) {
#ifdef Q_OS_MACOS
    return "/tmp/" + name;
#else
    return name;
#endif
}
} // namespace cad
