#pragma once
#include "commands/geometry.h"
namespace cad {
Obj parseDxf(const QByteArray &source, Obj blank);
QByteArray writeDxf(const Document &document, int version);
} // namespace cad
