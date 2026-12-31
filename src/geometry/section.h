#pragma once
#include "geometry.h"

namespace cad {
// Intersect equally spaced horizontal rows in the hatch frame with the
// analytic edges. A half-open Y range counts shared vertices once. Splitting
// each arc at its Y extrema makes each interval single-valued in X.
class SectionRows {
    Point center;
    double angle, step, first;
    std::vector<std::vector<double>> rows;
    size_t crossings = 0;
    Point local(Point p) const { return rotated(p - center, -angle); }
    Point world(Point p) const { return center + rotated(p, angle); }
    template <class X> void span(double lower, double upper, X x) {
        if (lower > upper)
            std::swap(lower, upper);
        if (!(upper > lower))
            return;
        auto start = std::clamp(std::floor((lower - first) / step), 0., double(rows.size()));
        for (size_t i = size_t(start); i < rows.size(); ++i) {
            auto y = first + i * step;
            if (y >= upper || crossings > 131072)
                break;
            if (y >= lower) {
                rows[i].push_back(x(y));
                ++crossings;
            }
        }
    }
    void side(Point c, double r, double a, double b, double sign) {
        span(a, b, [&](double y) {
            auto d = y - c.y;
            return c.x + sign * std::sqrt(std::max(0., (r - d) * (r + d)));
        });
    }
    void edge(Point a, Point b) {
        a = local(a);
        b = local(b);
        span(a.y, b.y, [&](double y) { return a.x + (b.x - a.x) * ((y - a.y) / (b.y - a.y)); });
    }
    void curved(const Polyline &path, size_t i) {
        auto arc = path.curve(i);
        auto c = local(arc.center);
        auto chord = path.chord(i);
        if (path.bulge(i) < 0)
            std::swap(chord.start, chord.end);
        double start = arc.startAngle - angle;
        double y = local(chord.start).y;
        std::vector<std::pair<double, double>> cuts;
        for (double sign : {-1., 1.}) {
            auto t = positiveAngle(sign * fullTurn / 4 - start);
            if (t > 1e-13 && t < arc.sweep - 1e-13)
                cuts.emplace_back(t, c.y + sign * arc.radius);
        }
        std::sort(cuts.begin(), cuts.end());
        cuts.emplace_back(arc.sweep, local(chord.end).y);
        double last = 0;
        for (auto [t, end] : cuts) {
            side(c, arc.radius, y, end, std::cos(start + (last + t) * .5) < 0 ? -1 : 1);
            last = t;
            y = end;
        }
    }

  public:
    SectionRows(Point low, Point high, Point origin, double angle, double spacing, size_t maxRows)
        : center((low + high) * .5), angle(angle), step(spacing), first(0) {
        auto radius = (high - low).norm() * .5;
        if (spacing <= 0 || !std::isfinite(spacing) || 2 * radius / spacing > maxRows)
            return;
        first = std::remainder(local(origin).y + radius, step) - radius;
        if (first < -radius)
            first += step;
        rows.resize(size_t(std::ceil(2 * radius / step)) + 1);
    }
    void add(const Polyline &path) {
        for (size_t i = 0; i < path.count(); ++i) {
            auto segment = path.chord(i);
            if (path.bulge(i))
                curved(path, i);
            else
                edge(segment.start, segment.end);
        }
    }
    void add(const Rectangle &r) {
        Point b{r.high.x, r.low.y}, d{r.low.x, r.high.y};
        edge(r.low, b);
        edge(b, r.high);
        edge(r.high, d);
        edge(d, r.low);
    }
    void add(const Circle &disk) {
        auto c = local(disk.center);
        for (double sign : {-1., 1.})
            side(c, disk.radius, c.y - disk.radius, c.y + disk.radius, sign);
    }
    template <class Emit> bool draw(Emit emitLine) {
        if (rows.empty() || crossings > 131072)
            return false;
        for (size_t i = 0; i < rows.size(); ++i) {
            auto &xs = rows[i];
            if (xs.size() % 2 != 0)
                return false;
            std::sort(xs.begin(), xs.end());
            auto y = first + i * step;
            for (size_t j = 0; j < xs.size(); j += 2)
                if (xs[j + 1] > xs[j])
                    emitLine(world({xs[j], y}), world({xs[j + 1], y}));
        }
        return true;
    }
};
} // namespace cad
