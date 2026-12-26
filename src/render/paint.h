#pragma once
#include "document/document.h"
#include <QPainter>
namespace cad {
struct ScreenStyle {
    QColor background{"#14202c"};
    double pixelsPerMm = 0;
};
QString dimensionText(const Annotation &annotation);
QPen layerPen(const Layer &layer, double paperScale = 0, bool mono = false,
              const ScreenStyle &style = {});
void paintEntity(QPainter &painter, const Document &model, const Entity &e, double scale,
                 QPointF origin, bool selected = false, double paperScale = 0, bool mono = false,
                 const ScreenStyle &style = {});
} // namespace cad
