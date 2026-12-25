#pragma once
#include "document.h"
#include "geometry/intersections.h"
#include <functional>
namespace cad {
using Lookup = std::function<const Entity *(int)>;
// A material region is explicit. Do not infer holes from containment alone.
inline bool region(const Shape &outer, const std::vector<int> &holes, const Lookup &lookup,
                   double &area) {
    auto r = std::get_if<Rectangle>(&outer);
    auto disk = std::get_if<Circle>(&outer);
    auto poly = std::get_if<Polyline>(&outer);
    if (poly) {
        if (!poly->closed || poly->count() < 3 ||
            std::any_of(poly->bulges.begin(), poly->bulges.end(), [](double x) { return x != 0; }))
            return false;
        for (size_t i = 0; i < poly->count(); ++i)
            for (size_t j = 0; j < i; ++j) {
                auto hit = intersect(poly->chord(i), poly->chord(j));
                if (hit.overlap ||
                    (!hit.points.empty() && j + 1 != i && !(j == 0 && i + 1 == poly->count())))
                    return false;
            }
        area = std::abs(poly->signedArea());
        if (area < 1e-12)
            return false;
    }
    if (!poly && !r && !disk)
        return false;
    if (!poly)
        area = r ? r->area() : disk->area();
    std::vector<Circle> seen;
    for (int id : holes) {
        auto target = lookup(id);
        auto c = target ? std::get_if<Circle>(&target->shape) : nullptr;
        if (!c)
            return false;
        auto eps = tolerance(c->center);
        if (poly) {
            bool inside = false;
            for (size_t i = 0; i < poly->count(); ++i) {
                auto line = poly->chord(i);
                if (line.distance(c->center) <= c->radius + eps)
                    return false;
                auto [a, b] = line;
                if ((a.y > c->center.y) != (b.y > c->center.y) &&
                    c->center.x < a.x + (b.x - a.x) * (c->center.y - a.y) / (b.y - a.y))
                    inside = !inside;
            }
            if (!inside)
                return false;
        } else if (r) {
            auto b = c->bounds();
            if (b.low.x <= r->low.x + eps || b.low.y <= r->low.y + eps ||
                b.high.x >= r->high.x - eps || b.high.y >= r->high.y - eps)
                return false;
        } else if ((disk->center - c->center).norm() + c->radius >= disk->radius - eps)
            return false;
        for (auto other : seen)
            if ((c->center - other.center).norm() <= c->radius + other.radius + eps)
                return false;
        seen.push_back(*c);
        area -= c->area();
    }
    return true;
}
inline bool updateAnnotation(Annotation &mark, const Lookup &lookup) {
    if (mark.literal())
        return true;
    auto source = lookup(mark.source);
    mark.orphan = true;
    mark.value = 0;
    if (!source)
        return false;
    auto &shape = source->shape;
    if (mark.type == "hatch") {
        if (!region(shape, mark.holes, lookup, mark.value))
            return false;
        auto box = bounds(shape);
        mark.a = box.low;
        mark.b = box.high;
        mark.position = box.low;
    } else if (mark.type == "arcLength" || mark.type == "angular") {
        auto arc = std::get_if<Arc>(&shape);
        if (!arc)
            return false;
        mark.a = arc->start();
        mark.b = arc->end();
        mark.value = mark.type == "angular" ? arc->sweep : arc->length();
    } else if (mark.type == "ordinateX" || mark.type == "ordinateY") {
        auto node = std::get_if<Node>(&shape);
        if (!node)
            return false;
        mark.a = mark.b = node->position;
        mark.value = mark.type == "ordinateX" ? mark.a.x : mark.a.y;
    } else if (mark.type == "centerMark") {
        auto circle = std::get_if<Circle>(&shape);
        if (!circle)
            return false;
        mark.position = circle->center;
        mark.a = circle->bounds().low;
        mark.b = circle->bounds().high;
    } else if (mark.type == "diameter" || mark.type == "radius" || mark.type == "holeCallout") {
        auto c = std::get_if<Circle>(&shape);
        if (!c)
            return false;
        auto v = mark.position - c->center;
        auto axis = v.norm() > 0 ? v * (c->radius / v.norm()) : Point{c->radius, 0};
        mark.a = mark.type == "radius" ? c->center : c->center - axis;
        mark.b = c->center + axis;
        mark.value = c->radius * (mark.type == "radius" ? 1 : 2);
    } else {
        if (auto l = std::get_if<Line>(&shape)) {
            mark.a = l->start;
            mark.b = l->end;
        } else if (auto r = std::get_if<Rectangle>(&shape)) {
            mark.a = r->low;
            mark.b = r->high;
        } else
            return false;
        auto d = mark.b - mark.a;
        mark.value = mark.type == "rotated"      ? std::abs(d.dot(rotated({1, 0}, mark.axis)))
                     : mark.type == "horizontal" ? std::abs(d.x)
                     : mark.type == "vertical"   ? std::abs(d.y)
                                                 : d.norm();
        if (mark.value <= tolerance(mark.a))
            return false;
    }
    mark.orphan = false;
    return true;
}
inline const Entity *byId(const std::vector<Entity> &items, int id) {
    auto it =
        std::lower_bound(items.begin(), items.end(), id, [](auto &e, int i) { return e.id < i; });
    return it == items.end() || it->id != id ? nullptr : &*it;
}
} // namespace cad
