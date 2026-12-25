#pragma once
#include "automation/service.h"
namespace cad {
struct FileRevision {
    QString path;
    QByteArray digest;
};
Obj readDrawing(DocumentService &target, const QString &source, FileRevision *track = nullptr,
                const QString &inputUnits = {});
Obj saveTracked(const DocumentService &source, const QString &destination, FileRevision &track);
Obj saveDrawing(const DocumentService &source, const QString &destination, bool replace);
} // namespace cad
