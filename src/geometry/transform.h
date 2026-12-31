#pragma once
#include "geometry.h"
namespace cad {
// Similarity transform about an origin. Reflection about a directed line is
// conjugation followed by rotation through twice the direction angle.
struct Similarity {
    Point origin;
    double angle = 0, factor = 1;
    bool reflect = false;
    Point operator()(Point p) const {
        Point v = p - origin;
        if (reflect)
            v.y = -v.y;
        return origin + rotated(v * factor, angle);
    }
    Shape operator()(const Shape &source) const {
        Shape result = source;
        if (auto rect = std::get_if<Rectangle>(&source)) {
            auto corners = rect->vertices();
            result = Polyline{{corners.begin(), corners.end()}, {}, true};
        }
        std::visit(
            [&](auto &shape) {
                using T = std::decay_t<decltype(shape)>;
                if constexpr (std::is_same_v<T, Line> || std::is_same_v<T, Construction>) {
                    shape.start = (*this)(shape.start);
                    shape.end = (*this)(shape.end);
                }
                if constexpr (std::is_same_v<T, Block>) {
                    shape.position = (*this)(shape.position);
                    shape.angle = positiveAngle(shape.angle + angle);
                    shape.scale *= factor;
                    shape.resolved.reset();
                }
                if constexpr (std::is_same_v<T, Node>)
                    shape.position = (*this)(shape.position);
                if constexpr (std::is_same_v<T, Circle> || std::is_same_v<T, Arc>) {
                    shape.center = (*this)(shape.center);
                    shape.radius *= factor;
                }
                if constexpr (std::is_same_v<T, Arc>)
                    shape.startAngle = positiveAngle(
                        angle + (reflect ? -shape.startAngle - shape.sweep : shape.startAngle));
                if constexpr (std::is_same_v<T, Ellipse>) {
                    shape.center = (*this)(shape.center);
                    shape.rx *= factor;
                    shape.ry *= factor;
                    shape.angle = positiveAngle(angle + (reflect ? -shape.angle : shape.angle));
                    if (reflect)
                        shape.startAngle = positiveAngle(-shape.startAngle - shape.sweep);
                }
                if constexpr (std::is_same_v<T, Spline>)
                    for (auto &p : shape.controls)
                        p = (*this)(p);
                if constexpr (std::is_same_v<T, Polyline>) {
                    for (auto &p : shape.vertices)
                        p = (*this)(p);
                    if (reflect)
                        for (auto &b : shape.bulges)
                            b = -b;
                }
            },
            result);
        return result;
    }
};
} // namespace cad
