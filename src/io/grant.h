#pragma once
#include <QDeadlineTimer>
#include <QFileDevice>
#include <atomic>
#include <functional>
#include <memory>
namespace cad {
class Directory;
// Desktop replacement targets carry only a name. A fresh file additionally
// needs a live handle to the directory approved by the owner.
struct FileTarget {
    QString path;
    QDeadlineTimer expiry{QDeadlineTimer::Forever};
    std::shared_ptr<const Directory> parent;
    std::shared_ptr<std::atomic_bool> cancellation;
    std::function<bool()> confirmCommit;
    FileTarget() = default;
    FileTarget(const QString &name) : path(name) {}
    bool isEmpty() const { return path.isEmpty(); }
    void clear() {
        path.clear();
        parent.reset();
        confirmCommit = {};
        cancellation.reset();
    }
};
FileTarget newFileGrant(const QString &path);
bool validGrant(const FileTarget &target);
class FreshOutput {
    struct Pending;
    std::unique_ptr<Pending> pending;

  public:
    explicit FreshOutput(FileTarget target);
    ~FreshOutput();
    QFileDevice *open();
    bool commit();
};
} // namespace cad
