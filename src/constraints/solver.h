#pragma once
#include "geometry/geometry.h"
#include <map>
#include <optional>
namespace cad {
using Drivers = std::map<std::string, double>;
namespace sketch {
enum class Status { valid, unsupported, conflict, redundant };
inline int freedom(const Shape &s) {
    if (std::holds_alternative<Node>(s))
        return 2;
    if (std::holds_alternative<Line>(s) || std::holds_alternative<Rectangle>(s))
        return 4;
    if (std::holds_alternative<Circle>(s))
        return 3;
    if (std::holds_alternative<Arc>(s))
        return 5;
    return -1;
}
inline int remaining(const Shape &s, const Drivers &values) {
    if (values.contains("fixed"))
        return 0;
    return freedom(s) - int(values.size()) - int(values.contains("anchor"));
}
inline Point origin(const Shape &s) {
    if (auto v = std::get_if<Node>(&s))
        return v->position;
    if (auto v = std::get_if<Rectangle>(&s))
        return v->low;
    if (auto v = std::get_if<Line>(&s))
        return v->start;
    if (auto v = std::get_if<Arc>(&s))
        return v->center;
    return std::get<Circle>(s).center;
}
// Closed-form projection for an isolated primitive. Only independent drivers are accepted.
inline Status project(Shape &s, const Drivers &drivers, bool apply) {
    if (drivers.empty())
        return Status::valid;
    if (freedom(s) < 0)
        return Status::unsupported;
    if (drivers.contains("horizontal") && drivers.contains("vertical"))
        return Status::conflict;
    if (drivers.contains("fixed") && drivers.size() > 1)
        return Status::redundant;
    if (drivers.contains("radius") && drivers.contains("diameter"))
        return drivers.at("radius") * 2 == drivers.at("diameter") ? Status::redundant
                                                                  : Status::conflict;
    auto line = std::get_if<Line>(&s);
    auto rect = std::get_if<Rectangle>(&s);
    auto circle = std::get_if<Circle>(&s);
    auto arc = std::get_if<Arc>(&s);
    double tol = tolerance(origin(s));
    for (auto &[key, value] : drivers) {
        if (!std::isfinite(value) || value <= 0)
            return Status::conflict;
        if (key == "anchor" || key == "fixed" || key == "horizontal" || key == "vertical") {
            if (value != 1)
                return Status::conflict;
            if (key == "anchor" || key == "fixed")
                continue;
        }
        if (line && (key == "horizontal" || key == "vertical" || key == "length")) {
            auto d = line->end - line->start;
            auto length = d.norm();
            if (key == "length") {
                if (!apply && std::abs(length - value) > tol)
                    return Status::conflict;
                if (apply)
                    line->end = line->start + d * (value / length);
            } else {
                bool horizontal = key == "horizontal";
                if (!apply && std::abs(horizontal ? d.y : d.x) > tol)
                    return Status::conflict;
                if (apply)
                    line->end = line->start + (horizontal ? Point{d.x < 0 ? -length : length, 0}
                                                          : Point{0, d.y < 0 ? -length : length});
            }
        } else if (rect && (key == "width" || key == "height")) {
            auto &end = key == "width" ? rect->high.x : rect->high.y;
            auto start = key == "width" ? rect->low.x : rect->low.y;
            if (!apply && std::abs(end - start - value) > tol)
                return Status::conflict;
            if (apply)
                end = start + value;
        } else if ((circle || arc) && (key == "radius" || key == "diameter")) {
            auto &radius = circle ? circle->radius : arc->radius;
            auto target = key == "radius" ? value : value * .5;
            if (!apply && std::abs(radius - target) > tol)
                return Status::conflict;
            if (apply)
                radius = target;
        } else
            return Status::unsupported;
    }
    if (!std::visit([](auto &x) { return x.valid(); }, s))
        return Status::conflict;
    return apply ? project(s, drivers, false) : Status::valid;
}
} // namespace sketch
} // namespace cad
