#pragma once
#include "geometry.h"
namespace cad {
struct Intersection {
    bool overlap = false;
    std::vector<Point> points;
};
inline double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
inline Point normal(Point p) { return {-p.y, p.x}; }
inline Intersection intersect(Line a, Line b) {
    auto u = a.end - a.start, v = b.end - b.start, w = b.start - a.start;
    auto det = cross(u, v);
    double eps = std::max(tolerance(a.start), tolerance(b.start));
    if (std::abs(det) <= 1e-12 * u.norm() * v.norm()) {
        if (std::abs(cross(w, u)) > eps * u.norm())
            return {};
        double x = w.dot(u) / u.dot(u), y = (b.end - a.start).dot(u) / u.dot(u);
        double low = std::max(0., std::min(x, y)), high = std::min(1., std::max(x, y));
        if ((high - low) * u.norm() > eps)
            return {true, {}};
        if ((low - high) * u.norm() <= eps)
            return {false, {a.start + u * std::clamp(low, 0., 1.)}};
        return {};
    }
    auto t = cross(w, v) / det, s = cross(w, u) / det;
    if (t < -eps / u.norm() || t > 1 + eps / u.norm() || s < -eps / v.norm() ||
        s > 1 + eps / v.norm())
        return {};
    return {false, {a.start + u * std::clamp(t, 0., 1.)}};
}
inline Intersection intersect(Line line, Circle c) {
    auto direction = (line.end - line.start) * (1 / line.length());
    auto t = (c.center - line.start).dot(direction);
    auto foot = line.start + direction * t;
    double d = (c.center - foot).norm(), eps = tolerance(c.center);
    if (d > c.radius + eps)
        return {};
    Intersection out;
    auto add = [&](double along) {
        if (along >= -eps && along <= line.length() + eps)
            out.points.push_back(line.start + direction * std::clamp(along, 0., line.length()));
    };
    if (std::abs(d - c.radius) <= eps)
        add(t);
    else {
        double h = std::sqrt((c.radius - d) * (c.radius + d));
        add(t - h);
        add(t + h);
    }
    return out;
}
inline Intersection intersect(Circle a, Circle b) {
    auto delta = b.center - a.center;
    double d = delta.norm(), eps = std::max(tolerance(a.center), tolerance(b.center));
    double sum = a.radius + b.radius, diff = a.radius - b.radius;
    if (d <= eps)
        return {std::abs(diff) <= eps, {}};
    if (d > sum + eps || d < std::abs(diff) - eps)
        return {};
    auto axis = delta * (1 / d);
    auto x = (d * d + sum * diff) / (2 * d);
    auto mid = a.center + axis * x;
    if (std::abs(sum - d) <= eps || std::abs(std::abs(diff) - d) <= eps)
        return {false, {mid}};
    auto off =
        normal(axis) * (std::sqrt((sum + d) * (sum - d) * (d + diff) * (d - diff)) / (2 * d));
    return {false, {mid - off, mid + off}};
}
inline std::vector<Point> tangencies(Point p, Circle c) {
    auto delta = p - c.center;
    double d = delta.norm();
    if (d <= c.radius + tolerance(c.center))
        return {};
    auto axis = delta * (1 / d);
    double x = c.radius * c.radius / d;
    auto mid = c.center + axis * x;
    auto off = normal(axis) * std::sqrt((c.radius - x) * (c.radius + x));
    return {mid - off, mid + off};
}
inline Intersection intersectBasic(const Shape &a, const Shape &b) {
    auto l = std::get_if<Line>(&a), m = std::get_if<Line>(&b);
    auto c = std::get_if<Circle>(&a), d = std::get_if<Circle>(&b);
    if (l && m)
        return intersect(*l, *m);
    if (l && d)
        return intersect(*l, *d);
    if (m && c)
        return intersect(*m, *c);
    if (c && d)
        return intersect(*c, *d);
    return {};
}
} // namespace cad
