#pragma once
#include "document/document.h"
#include <QPainter>
namespace cad {
QPen layerPen(const Layer &layer, double paperScale = 0, bool mono = false);
void paintEntity(QPainter &painter, const Document &model, const Entity &e, double scale,
                 QPointF origin, bool selected = false, double paperScale = 0, bool mono = false);
} // namespace cad
