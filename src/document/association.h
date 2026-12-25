#pragma once
#include "document.h"
#include "geometry/intersections.h"
#include <functional>
namespace cad {
using Lookup = std::function<const Entity *(int)>;
// A material region is explicit. Do not infer holes from containment alone.
bool region(const Shape &outer, const std::vector<int> &holes, const Lookup &lookup, double &area);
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
    } else if (mark.type == "angle") {
        auto other = lookup(mark.reference);
        auto a = std::get_if<Line>(&shape), b = other ? std::get_if<Line>(&other->shape) : nullptr;
        if (!a || !b)
            return false;
        auto u = a->end - a->start, v = b->end - b->start;
        auto det = cross(u, v);
        if (std::abs(det) <= 1e-12 * u.norm() * v.norm())
            return false;
        mark.a = a->start + u * (cross(b->start - a->start, v) / det);
        mark.b = mark.a;
        if (!mark.a.valid())
            return false;
        mark.value = std::atan2(std::abs(det), u.dot(v));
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
        if (mark.chain()) {
            auto path = std::get_if<Polyline>(&shape);
            if (!path || mark.vertex < 1 || size_t(mark.vertex) >= path->vertices.size())
                return false;
            mark.a = path->vertices[mark.type == "continued" ? mark.vertex - 1 : 0];
            mark.b = path->vertices[mark.vertex];
        } else if (auto l = std::get_if<Line>(&shape)) {
            mark.a = l->start;
            mark.b = l->end;
        } else if (auto r = std::get_if<Rectangle>(&shape)) {
            mark.a = r->low;
            mark.b = r->high;
        } else
            return false;
        auto d = mark.b - mark.a;
        mark.value = (mark.type == "rotated" || mark.chain())
                         ? std::abs(d.dot(rotated({1, 0}, mark.axis)))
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
