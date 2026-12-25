#pragma once
#include <QDir>
#include <QFileInfo>
namespace cad {
// The owner supplies a specific filename at launch or in a file dialog. Resolve
// its directory once. Treat aliases in that directory as changes to the grant.
inline QString newFileGrant(const QString &path) {
    QFileInfo info(path);
    const auto dir = info.absoluteDir().canonicalPath();
    const auto name = info.fileName();
    if (dir.isEmpty() || name.isEmpty() || name == "." || name == ".." || info.exists() ||
        info.isSymbolicLink() || info.isJunction())
        return {};
#ifdef Q_OS_WIN
    if (name.contains(':') || name.endsWith('.') || name.endsWith(' '))
        return {};
#endif
    return QDir(dir).filePath(name);
}
inline bool validGrant(const QString &path) {
    return !path.isEmpty() && newFileGrant(path) == path;
}
} // namespace cad
