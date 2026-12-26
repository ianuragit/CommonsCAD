#include "grant.h"
#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QUuid>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace cad {
class Directory {
  public:
#ifdef Q_OS_WIN
    HANDLE handle = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION info{};
    explicit Directory(const QString &path) {
        // Hold the chosen directory without FILE_SHARE_DELETE.
        auto native = QDir::toNativeSeparators(path).toStdWString();
        handle = CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle != INVALID_HANDLE_VALUE && !GetFileInformationByHandle(handle, &info)) {
            CloseHandle(handle);
            handle = INVALID_HANDLE_VALUE;
        }
    }
    bool valid() const {
        return handle != INVALID_HANDLE_VALUE &&
               (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
               !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
    }
    bool same(const Directory &other) const {
        return valid() && other.valid() &&
               info.dwVolumeSerialNumber == other.info.dwVolumeSerialNumber &&
               info.nFileIndexHigh == other.info.nFileIndexHigh &&
               info.nFileIndexLow == other.info.nFileIndexLow;
    }
    ~Directory() {
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }
#else
    int fd = -1;
    explicit Directory(const QString &path) {
        if (!path.startsWith('/'))
            return;
        constexpr int flags = O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC;
        fd = ::open("/", flags);
        for (auto &part : path.split('/', Qt::SkipEmptyParts)) {
            if (fd < 0)
                break;
            auto next = ::openat(fd, QFile::encodeName(part).constData(), flags);
            ::close(fd);
            fd = next;
        }
    }
    bool valid() const { return fd >= 0; }
    bool same(const Directory &other) const {
        struct stat a{}, b{};
        return valid() && other.valid() && !::fstat(fd, &a) && !::fstat(other.fd, &b) &&
               a.st_dev == b.st_dev && a.st_ino == b.st_ino;
    }
    ~Directory() {
        if (valid())
            ::close(fd);
    }
#endif
    Directory(const Directory &) = delete;
    Directory &operator=(const Directory &) = delete;
};
FileTarget newFileGrant(const QString &path) {
    if (path.contains(QChar::Null))
        return {};
    QFileInfo info(path);
    const auto dir = info.absoluteDir().canonicalPath();
    const auto name = info.fileName();
    if (dir.isEmpty() || name.isEmpty() || name == "." || name == ".." || info.exists() ||
        info.isSymbolicLink() || info.isJunction())
        return {};
#ifdef Q_OS_WIN
    auto base = name.section('.', 0, 0).trimmed().toUpper();
    if (name.contains(':') || name.endsWith('.') || name.endsWith(' ') || base == "CON" ||
        base == "NUL" || base == "AUX" || base == "PRN" ||
        (base.size() == 4 && (base.startsWith("COM") || base.startsWith("LPT")) &&
         base.back().isNumber()))
        return {};
#endif
    FileTarget target(QDir(dir).filePath(name));
    target.parent = std::make_shared<Directory>(dir);
    return target.parent->valid() ? target : FileTarget{};
}
bool validGrant(const FileTarget &target) {
    if (!target.parent || target.expiry.hasExpired() ||
        (target.cancellation && target.cancellation->load()))
        return false;
    auto current = newFileGrant(target.path);
    return current.parent && target.path == current.path && target.parent->same(*current.parent);
}
struct FreshOutput::Pending {
    FileTarget target;
#ifdef Q_OS_WIN
    QTemporaryFile file;
#else
    QFile file;
    QByteArray name;
    bool owned() const {
        if (name.isEmpty() || !file.isOpen())
            return false;
        struct stat a{}, b{};
        return !::fstat(file.handle(), &a) &&
               !::fstatat(target.parent->fd, name.constData(), &b, AT_SYMLINK_NOFOLLOW) &&
               a.st_ino == b.st_ino && a.st_dev == b.st_dev;
    }
    ~Pending() {
        if (owned())
            ::unlinkat(target.parent->fd, name.constData(), 0);
    }
#endif
    bool published = false;
};
FreshOutput::FreshOutput(FileTarget target) : pending(std::make_unique<Pending>()) {
    pending->target = std::move(target);
}
FreshOutput::~FreshOutput() = default;
QFileDevice *FreshOutput::open() {
    auto &p = *pending;
    if (p.file.isOpen() || p.published || !validGrant(p.target))
        return nullptr;
#ifdef Q_OS_WIN
    p.file.setFileTemplate(QFileInfo(p.target.path).absolutePath() + "/.commonscad-XXXXXX");
    if (!p.file.open())
        return nullptr;
#else
    p.name = ".commonscad-" + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    int fd = ::openat(p.target.parent->fd, p.name.constData(),
                      O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return nullptr;
    if (!p.file.open(fd, QIODevice::ReadWrite, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        ::unlinkat(p.target.parent->fd, p.name.constData(), 0);
        return nullptr;
    }
#endif
    return &p.file;
}
bool FreshOutput::commit() {
    auto &p = *pending;
    if (p.published || !p.file.isOpen() || p.file.error() != QFileDevice::NoError ||
        !p.file.flush() || !validGrant(p.target) ||
        (p.target.confirmCommit && (!p.target.confirmCommit() || !validGrant(p.target))))
        return false;
#ifdef Q_OS_WIN
    // QTemporaryFile::rename never falls back to copy and delete.
    p.file.close();
    if (!p.file.rename(p.target.path))
        return false;
    p.file.setAutoRemove(false);
#else
    int dir = p.target.parent->fd;
    auto name = QFile::encodeName(QFileInfo(p.target.path).fileName());
    if (!p.owned() || ::fsync(p.file.handle()) ||
        ::linkat(dir, p.name.constData(), dir, name.constData(), 0))
        return false;
#endif
    p.published = true;
    return true;
}
} // namespace cad
