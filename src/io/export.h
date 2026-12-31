#pragma once
#include "commands/geometry.h"
#include "grant.h"
class QPainter;
namespace cad {
void paintSheet(QPainter &p, const Document &model, const Sheet &sheet, double units);
Obj plot(const Document &model, const FileTarget &target, double scale, int dpi, bool replace,
         bool preview, int version = 2013, Arr layouts = {});
} // namespace cad
