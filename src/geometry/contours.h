#pragma once
#include "picking.h"
namespace cad {
// Simple profiles may touch only at the common endpoint of consecutive edges.
inline bool simplePath(const Polyline &p) {
    if (!p.valid())
        return false;
    auto segments = edges(p);
    for (size_t i = 0; i < segments.size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            auto hit = edgeIntersection(segments[i], segments[j]);
            if (hit.overlap)
                return false;
            for (auto q : hit.points) {
                if (i == j + 1 && (p.vertices[i] - q).norm() <= tolerance(q))
                    continue;
                if (p.closed && j == 0 && i + 1 == p.count() &&
                    (p.vertices[0] - q).norm() <= tolerance(q))
                    continue;
                return false;
            }
        }
    return true;
}
inline double directedAngle(Point u, Point v) { return std::atan2(cross(u, v), u.dot(v)); }
inline Point unit(Point v) { return v * (1 / v.norm()); }
enum class Join { Miter, Round, Bevel };
struct OffsetEdge {
    Point a, b, ta, tb;
    std::optional<Circle> circle;
    int sign = 0;
};
inline std::optional<OffsetEdge> offsetEdge(const Polyline &p, size_t i, double d) {
    auto [a, b] = p.chord(i);
    if (!p.bulge(i)) {
        auto t = unit(b - a), shift = normal(t) * d;
        return OffsetEdge{a + shift, b + shift, t, t, {}};
    }
    auto arc = p.curve(i);
    int sign = p.bulge(i) > 0 ? 1 : -1;
    auto radius = arc.radius - d * sign;
    if (radius <= tolerance(arc.center))
        return {};
    auto u = unit(a - arc.center), v = unit(b - arc.center);
    return OffsetEdge{arc.center + u * radius, arc.center + v * radius,    normal(u) * sign,
                      normal(v) * sign,        Circle{arc.center, radius}, sign};
}
// Supporting lines or circles intersect at the candidate for a trimmed or mitered corner.
inline std::vector<Point> supportingHits(const OffsetEdge &prev, const OffsetEdge &next) {
    if (prev.circle && next.circle)
        return intersect(*prev.circle, *next.circle).points;
    auto lineCircle = [](Point base, Point dir, Circle c) {
        auto foot = base + dir * (c.center - base).dot(dir);
        auto dist = (foot - c.center).norm();
        if (dist > c.radius + tolerance(c.center))
            return std::vector<Point>{};
        double h = std::sqrt(std::max(0., (c.radius - dist) * (c.radius + dist)));
        return std::vector<Point>{foot - dir * h, foot + dir * h};
    };
    if (prev.circle)
        return lineCircle(next.a, next.ta, *prev.circle);
    if (next.circle)
        return lineCircle(prev.b, prev.tb, *next.circle);
    auto det = cross(prev.tb, next.ta);
    if (std::abs(det) < 1e-12)
        return {};
    return {prev.b + prev.tb * (cross(next.a - prev.b, next.ta) / det)};
}
inline std::optional<Polyline> offsetPath(const Polyline &p, double d, Join mode) {
    if (!simplePath(p))
        return {};
    std::vector<OffsetEdge> parts;
    for (size_t i = 0; i < p.count(); ++i) {
        auto part = offsetEdge(p, i, d);
        if (!part)
            return {};
        parts.push_back(*part);
    }
    std::vector<double> links(p.count());
    for (size_t i = 0; i + !p.closed < p.count(); ++i) {
        auto &prev = parts[i], &next = parts[(i + 1) % parts.size()];
        if ((prev.b - next.a).norm() <= tolerance(prev.b)) {
            next.a = prev.b;
            continue;
        }
        double turn = directedAngle(prev.tb, next.ta);
        if (std::abs(turn) >= fullTurn / 2 - 1e-10)
            return {};
        if (mode != Join::Miter && d * turn < 0) {
            if (mode == Join::Round)
                links[i] = std::tan(turn / 4);
            continue;
        }
        auto hits = supportingHits(prev, next);
        if (hits.empty())
            return {};
        auto distance = [&](Point q) { return (q - prev.b).norm() + (q - next.a).norm(); };
        auto best = std::min_element(hits.begin(), hits.end(),
                                     [&](Point a, Point b) { return distance(a) < distance(b); });
        prev.b = next.a = *best;
    }
    Polyline out{{}, {}, p.closed};
    for (size_t i = 0; i < parts.size(); ++i) {
        auto &s = parts[i];
        out.vertices.push_back(s.a);
        double k = 0;
        if (s.circle) {
            auto angle = directedAngle(s.a - s.circle->center, s.b - s.circle->center);
            auto sweep = positiveAngle(s.sign * angle);
            if (std::abs(sweep - p.curve(i).sweep) >= fullTurn * .5)
                return {};
            k = s.sign * std::tan(sweep / 4);
        } else if ((s.b - s.a).dot(s.ta) <= tolerance(s.a))
            return {};
        out.bulges.push_back(k);
        if (i + 1 == parts.size() && !p.closed)
            out.vertices.push_back(s.b);
        else if ((s.b - parts[(i + 1) % parts.size()].a).norm() > tolerance(s.b)) {
            out.vertices.push_back(s.b);
            out.bulges.push_back(links[i]);
        }
    }
    if (!simplePath(out) || (p.closed && p.signedArea() * out.signedArea() <= 0))
        return {};
    return out;
}
inline std::optional<Arc> trimCircle(Circle circle, const Shape &boundary, Point pick) {
    if ((pick - circle.center).norm() <= tolerance(pick))
        return {};
    auto relative = [&](Point p) {
        return positiveAngle(directedAngle(pick - circle.center, p - circle.center));
    };
    std::vector<double> cuts;
    double eps = tolerance(circle.center) / circle.radius;
    for (auto &edge : edges(boundary)) {
        auto hits = edgeIntersection(circle, edge);
        if (hits.overlap)
            return {};
        for (auto p : hits.points) {
            auto t = relative(p);
            if (t <= eps || t >= fullTurn - eps)
                return {};
            cuts.push_back(t);
        }
    }
    if (cuts.size() < 2)
        return {};
    auto [lo, hi] = std::minmax_element(cuts.begin(), cuts.end());
    auto u = pick - circle.center;
    Arc result{circle.center, circle.radius, positiveAngle(std::atan2(u.y, u.x) + *lo), *hi - *lo};
    if (!result.valid())
        return {};
    return result;
}
// Fillet center loci: two parallel lines, or concentric circles for internal/external contact.
inline std::vector<Arc> tangentBlends(const Shape &a, const Shape &b, double r) {
    auto loci = [&](const Shape &s) {
        std::vector<OffsetEdge> result;
        for (int side : {1, -1}) {
            if (auto l = std::get_if<Line>(&s)) {
                auto d = unit(l->end - l->start);
                auto v = normal(d) * (side * r);
                result.push_back({l->start + v, l->end + v, d, d, {}});
            } else {
                auto c = std::get_if<Circle>(&s);
                auto arc = std::get_if<Arc>(&s);
                if (!c && !arc)
                    break;
                Circle curve = c ? *c : Circle{arc->center, arc->radius};
                curve.radius = std::abs(curve.radius + side * r);
                if (curve.radius > tolerance(curve.center))
                    result.push_back({{}, {}, {}, {}, curve});
            }
        }
        return result;
    };
    auto touch = [&](const Shape &s, Point center) -> std::optional<Point> {
        if (auto l = std::get_if<Line>(&s)) {
            auto v = unit(l->end - l->start);
            auto t = v.dot(center - l->start);
            if (t < 0 || t > l->length())
                return {};
            return l->start + v * t;
        }
        auto c = std::get_if<Circle>(&s);
        auto arc = std::get_if<Arc>(&s);
        auto disk = c ? *c : Circle{arc->center, arc->radius};
        auto delta = center - disk.center;
        if (delta.norm() <= tolerance(center))
            return {};
        for (auto sign : {1, -1}) {
            auto p = disk.center + unit(delta) * (disk.radius * sign);
            if (std::abs((p - center).norm() - r) <= tolerance(p) &&
                (!arc || arc->distance(p) <= tolerance(p)))
                return p;
        }
        return {};
    };
    std::vector<Arc> results;
    for (auto &x : loci(a))
        for (auto &y : loci(b))
            for (auto center : supportingHits(x, y)) {
                auto p = touch(a, center), q = touch(b, center);
                if (!p || !q)
                    continue;
                auto arc = Arc::fromDirections(center, *p, *q);
                if (arc.sweep > fullTurn * .5)
                    arc = Arc::fromDirections(center, *q, *p);
                if (arc.valid() && std::abs(arc.radius - r) <= tolerance(center) &&
                    std::none_of(results.begin(), results.end(), [&](auto &other) {
                        return (center - other.center).norm() <= tolerance(center);
                    }))
                    results.push_back(arc);
            }
    std::sort(results.begin(), results.end(), [](auto &l, auto &r) {
        return l.center.x == r.center.x ? l.center.y < r.center.y : l.center.x < r.center.x;
    });
    return results;
}
} // namespace cad
