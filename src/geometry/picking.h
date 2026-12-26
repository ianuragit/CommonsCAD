#pragma once
#include "curves.h"
namespace cad {
// Expand only the constituent edges, preserving signed polyline arcs as geometric loci.
inline std::vector<Shape> edges(const Shape &shape) {
    std::vector<Shape> out;
    if (auto b = std::get_if<Block>(&shape); b && b->resolved) {
        for (auto &part : b->resolved->parts) {
            auto sub = edges(part);
            out.insert(out.end(), sub.begin(), sub.end());
        }
    } else if (auto r = std::get_if<Rectangle>(&shape)) {
        auto v = r->vertices();
        for (size_t i = 0; i < 4; ++i)
            out.push_back(Line{v[i], v[(i + 1) % 4]});
    } else if (auto p = std::get_if<Polyline>(&shape)) {
        for (size_t i = 0; i < p->count(); ++i)
            if (p->bulge(i))
                out.emplace_back(p->curve(i));
            else
                out.emplace_back(p->chord(i));
    } else if (auto g = std::get_if<Construction>(&shape)) {
        if (auto segment = g->clip(g->bounds()); segment && segment->valid())
            out.push_back(*segment);
    } else if (std::holds_alternative<Line>(shape) || std::holds_alternative<Circle>(shape) ||
               std::holds_alternative<Arc>(shape))
        out.push_back(shape);
    return out;
}
// Keep general curves out of the straight/circular topology and trim paths.
inline bool parametric(const Shape &s) {
    return std::holds_alternative<Spline>(s) || std::holds_alternative<Ellipse>(s);
}
inline std::vector<Shape> intersectionEdges(const Shape &s) {
    if (parametric(s))
        return {s};
    if (auto block = std::get_if<Block>(&s); block && block->resolved) {
        std::vector<Shape> parts;
        for (auto &part : block->resolved->parts) {
            auto sub = intersectionEdges(part);
            parts.insert(parts.end(), sub.begin(), sub.end());
        }
        return parts;
    }
    return edges(s);
}
inline Intersection edgeIntersection(const Shape &a, const Shape &b) {
    if (auto line = std::get_if<Line>(&a)) {
        if (auto s = std::get_if<Spline>(&b))
            return intersect(*line, *s);
        if (auto e = std::get_if<Ellipse>(&b))
            return intersect(*line, *e);
    }
    if (parametric(a) && std::holds_alternative<Line>(b))
        return edgeIntersection(b, a);
    auto u = std::get_if<Arc>(&a), v = std::get_if<Arc>(&b);
    if (!u && !v)
        return intersectBasic(a, b);
    auto hit = intersectBasic(u ? Shape{Circle{u->center, u->radius}} : a,
                              v ? Shape{Circle{v->center, v->radius}} : b);
    if (hit.overlap && u && v) {
        hit.overlap = false;
        double eps = tolerance(u->center) / u->radius;
        auto t = positiveAngle(v->startAngle - u->startAngle);
        for (auto start : {t, t - fullTurn}) {
            auto lo = std::max(0., start), hi = std::min(u->sweep, start + v->sweep);
            if (hi - lo > eps)
                hit.overlap = true;
            else if (hi + eps >= lo)
                hit.points.push_back(u->at(u->startAngle + lo));
        }
    }
    std::erase_if(hit.points, [&](Point p) {
        return (u && u->distance(p) > tolerance(p)) || (v && v->distance(p) > tolerance(p));
    });
    return hit;
}
inline Intersection intersections(const std::vector<Shape> &a, const std::vector<Shape> &b) {
    Intersection result;
    for (auto &u : a) {
        // Knot insertion and independent evaluations can round a shared endpoint
        // in opposite directions. Keep the narrow phase's tolerance in the cull.
        auto box = bounds(u);
        double pad = std::max(tolerance(box.low), tolerance(box.high));
        box.low = box.low - Point{pad, pad};
        box.high = box.high + Point{pad, pad};
        for (auto &v : b) {
            if (!box.overlaps(bounds(v)))
                continue;
            auto hit = edgeIntersection(u, v);
            result.overlap |= hit.overlap;
            for (auto p : hit.points) {
                if (std::none_of(result.points.begin(), result.points.end(),
                                 [&](Point q) { return (p - q).norm() <= tolerance(p); }))
                    result.points.push_back(p);
                if (result.points.size() > 512)
                    return result;
            }
        }
    }
    return result;
}
inline bool inside(Box box, Point p) {
    return box.low.x <= p.x && box.low.y <= p.y && box.high.x >= p.x && box.high.y >= p.y;
}
inline bool windowHit(const Shape &shape, Box box, bool crossing) {
    auto b = bounds(shape);
    if (!box.overlaps(b))
        return false;
    if (auto g = std::get_if<Construction>(&shape))
        return crossing && g->clip(box).has_value();
    if (inside(box, b.low) && inside(box, b.high))
        return true;
    if (auto ref = std::get_if<Block>(&shape); ref && ref->resolved)
        return crossing && std::any_of(ref->resolved->parts.begin(), ref->resolved->parts.end(),
                                       [&](auto &part) { return windowHit(part, box, true); });
    if (!crossing)
        return false;
    if (auto text = std::get_if<Annotation>(&shape))
        return text->bounds().overlaps(box);
    auto window = edges(Rectangle{box.low, box.high});
    if (auto ellipse = std::get_if<Ellipse>(&shape);
        ellipse && inside(box, ellipse->at(ellipse->startAngle)))
        return true;
    if (auto spline = std::get_if<Spline>(&shape); spline && inside(box, spline->controls.front()))
        return true;
    auto curves = intersectionEdges(shape);
    for (auto &u : curves) {
        if (auto l = std::get_if<Line>(&u); l && inside(box, l->start))
            return true;
        if (auto a = std::get_if<Arc>(&u); a && inside(box, a->start()))
            return true;
        for (auto &v : window) {
            if (!std::get<Line>(v).valid())
                continue;
            auto result = edgeIntersection(u, v);
            if (result.overlap || !result.points.empty())
                return true;
        }
    }
    return false;
}
// Signed triangle and circular segment moments relative to the first vertex.
inline std::optional<Point> centroid(const Polyline &path) {
    if (!path.closed)
        return {};
    auto origin = path.vertices.front();
    double sum = 0;
    Point moment{};
    for (size_t i = 0; i < path.count(); ++i) {
        auto [a, b] = path.chord(i);
        auto u = a - origin, v = b - origin;
        double area = cross(u, v) / 2;
        moment = moment + (u + v) * (area / 3);
        sum += area;
        if (auto k = path.bulge(i)) {
            auto arc = path.curve(i);
            double segment =
                std::copysign(arc.radius * arc.radius * (arc.sweep - std::sin(arc.sweep)) / 2, k);
            double r = arc.radius * std::sin(arc.sweep / 2);
            auto direction = rotated({1, 0}, arc.startAngle + arc.sweep / 2);
            moment = moment + (arc.center - origin) * segment +
                     direction * std::copysign(2 * r * r * r / 3, k);
            sum += segment;
        }
    }
    if (std::abs(sum) <= std::pow(tolerance(origin), 2))
        return {};
    auto center = origin + moment * (1 / sum);
    return center.valid() ? std::optional<Point>(center) : std::nullopt;
}
inline std::vector<Point> grips(const Shape &shape) {
    if (auto l = std::get_if<Line>(&shape))
        return {l->start, l->end};
    if (auto n = std::get_if<Node>(&shape))
        return {n->position};
    if (auto p = std::get_if<Polyline>(&shape))
        return p->vertices;
    if (auto s = std::get_if<Spline>(&shape))
        return s->controls;
    if (auto c = std::get_if<Circle>(&shape))
        return {c->center, c->center + Point{c->radius, 0}};
    if (auto r = std::get_if<Rectangle>(&shape))
        return {r->low, r->high};
    return {};
}
} // namespace cad
