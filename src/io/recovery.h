#pragma once
#include "native.h"
#include <QDir>
#include <QLockFile>
#include <memory>
namespace cad {
// One file per window. A running owner keeps its snapshot out of other recovery lists.
class Recovery {
    QDir directory;
    QString path;
    std::unique_ptr<QLockFile> lock;
    int last = -1;
    static auto acquire(const QString &path) {
        auto candidate = std::make_unique<QLockFile>(path + ".lock");
        candidate->setStaleLockTime(0);
        if (!candidate->tryLock())
            candidate.reset();
        return candidate;
    }

  public:
    explicit Recovery(const QString &root) : directory(root) {}
    QFileInfoList available() const {
        QFileInfoList entries;
        for (auto &file :
             directory.entryInfoList({"*.cad2d"}, QDir::Files | QDir::NoSymLinks, QDir::Time))
            if (file.absoluteFilePath() != path && acquire(file.absoluteFilePath()))
                entries.append(file);
        return entries;
    }
    bool checkpoint(const DocumentService &service) {
        if (!service.model().dirty() || last == service.model().revision())
            return true;
        if (!lock) {
            if (!directory.mkpath("."))
                return false;
            path = directory.filePath(uuid() + ".cad2d");
            lock = acquire(path);
            if (!lock)
                return false;
        }
        if (!saveDrawing(service, path, true)["ok"].toBool())
            return false;
        last = service.model().revision();
        return true;
    }
    Obj restore(DocumentService &service, const QFileInfo &file) {
        if (lock || file.isSymLink() || file.absolutePath() != directory.absolutePath())
            return error({"FILE_ERROR", "snapshot"});
        auto candidate = acquire(file.absoluteFilePath());
        if (!candidate)
            return error({"FILE_ERROR", "snapshot"});
        auto reply = readDrawing(service, file.absoluteFilePath());
        if (reply["ok"].toBool()) {
            service.recovered();
            path = file.absoluteFilePath();
            lock = std::move(candidate);
            last = service.model().revision();
        }
        return reply;
    }
    void clear() {
        if (lock)
            QFile::remove(path);
        lock.reset();
        path.clear();
        last = -1;
    }
};
} // namespace cad
