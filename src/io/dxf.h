#pragma once
#include "commands/geometry.h"
namespace cad {
Obj dxfUnsupported(const QByteArray &source);
Obj parseDxf(const QByteArray &source, Obj blank, const QString &inputUnits = {});
QByteArray writeDxf(const Document &document, int version, Obj *losses = nullptr);
} // namespace cad
