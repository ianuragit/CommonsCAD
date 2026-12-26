#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <variant>
#include <vector>
namespace cad {
struct Point {
    double x = 0, y = 0;
    Point operator+(Point b) const { return {x + b.x, y + b.y}; }
    Point operator-(Point b) const { return {x - b.x, y - b.y}; }
    Point operator*(double k) const { return {x * k, y * k}; }
    double norm() const { return std::hypot(x, y); }
    double dot(Point b) const { return x * b.x + y * b.y; }
    bool valid() const { return std::abs(x) <= 1e9 && std::abs(y) <= 1e9; }
};
struct Box {
    Point low, high;
    void include(Point p) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    bool overlaps(Box b) const {
        return high.x >= b.low.x && high.y >= b.low.y && low.x <= b.high.x && low.y <= b.high.y;
    }
};
inline double tolerance(Point a) { return 1e-8 + 1e-12 * std::max(std::abs(a.x), std::abs(a.y)); }
struct Line {
    Point start, end;
    double length() const { return (end - start).norm(); }
    bool valid() const {
        return start.valid() && end.valid() &&
               length() > std::max(tolerance(start), tolerance(end));
    }
    Box bounds() const {
        Box box{start, start};
        box.include(end);
        return box;
    }
    double distance(Point p) const {
        auto v = end - start;
        return (start + v * std::clamp((p - start).dot(v) / v.dot(v), 0., 1.) - p).norm();
    }
};
struct Circle {
    Point center;
    double radius;
    Box bounds() const {
        Point d{radius, radius};
        return {center - d, center + d};
    }
    bool valid() const {
        return radius > tolerance(center) && bounds().low.valid() && bounds().high.valid();
    }
    double length() const { return 2 * std::numbers::pi * radius; }
    double area() const { return std::numbers::pi * radius * radius; }
    double distance(Point p) const { return std::abs((center - p).norm() - radius); }
};
// Axis-aligned closed polyline stored by opposite corners.
struct Rectangle {
    Point low, high;
    Box bounds() const { return {low, high}; }
    bool valid() const {
        auto size = high - low;
        return low.valid() && high.valid() &&
               std::min(size.x, size.y) > std::max(tolerance(low), tolerance(high));
    }
    std::array<Point, 4> vertices() const {
        return {low, Point{high.x, low.y}, high, Point{low.x, high.y}};
    }
    double length() const {
        auto d = high - low;
        return 2 * (d.x + d.y);
    }
    double area() const {
        auto d = high - low;
        return d.x * d.y;
    }
    double distance(Point p) const {
        auto v = vertices();
        double best = (p - low).norm();
        for (int i = 0; i < 4; i++)
            best = std::min(best, Line{v[i], v[(i + 1) % 4]}.distance(p));
        return best;
    }
};
struct Node {
    Point position;
    bool valid() const { return position.valid(); }
    Box bounds() const { return {position, position}; }
    double distance(Point p) const { return (position - p).norm(); }
    double length() const { return 0; }
};
inline constexpr double fullTurn = 2 * std::numbers::pi;
inline double positiveAngle(double a) {
    double r = std::fmod(a, fullTurn);
    return r < 0 ? r + fullTurn : r;
}
struct Arc {
    Point center;
    double radius, startAngle, sweep;
    static Arc fromDirections(Point center, Point start, Point end) {
        auto a = start - center, b = end - center;
        auto angle = std::atan2(a.y, a.x);
        return {center, a.norm(), angle,
                b.norm() > tolerance(center) ? positiveAngle(std::atan2(b.y, b.x) - angle) : 0.};
    }
    Point at(double angle) const {
        return center + Point{std::cos(angle), std::sin(angle)} * radius;
    }
    Point start() const { return at(startAngle); }
    Point end() const { return at(startAngle + sweep); }
    double length() const { return radius * sweep; }
    bool valid() const {
        return Circle{center, radius}.valid() && std::abs(startAngle) <= fullTurn && sweep > 0 &&
               sweep < fullTurn && Line{start(), end()}.valid();
    }
    bool contains(double angle) const { return positiveAngle(angle - startAngle) <= sweep; }
    Box bounds() const {
        Box b{start(), start()};
        b.include(end());
        for (int i = 0; i < 4; i++) {
            double angle = i * fullTurn / 4;
            if (contains(angle))
                b.include(at(angle));
        }
        return b;
    }
    double distance(Point p) const {
        auto v = p - center;
        if (contains(std::atan2(v.y, v.x)))
            return std::abs(v.norm() - radius);
        return std::min((start() - p).norm(), (end() - p).norm());
    }
};
inline Point rotated(Point p, double a) {
    return {p.x * std::cos(a) - p.y * std::sin(a), p.x * std::sin(a) + p.y * std::cos(a)};
}
// A signed bulge is tan(sweep / 4). Negative edges traverse their arc in reverse.
struct Polyline {
    std::vector<Point> vertices;
    std::vector<double> bulges;
    bool closed = false;
    size_t count() const { return vertices.empty() ? 0 : vertices.size() - !closed; }
    Line chord(size_t i) const { return {vertices[i], vertices[(i + 1) % vertices.size()]}; }
    double bulge(size_t i) const { return bulges.empty() ? 0 : bulges.at(i); }
    Arc curve(size_t i) const {
        auto [a, b] = chord(i);
        auto k = bulge(i);
        auto v = b - a;
        Point c = (a + b) * .5 + Point{-v.y, v.x} * ((1 / k - k) / 4);
        auto start = (k < 0 ? b : a) - c;
        return {c, start.norm(), std::atan2(start.y, start.x), 4 * std::atan(std::abs(k))};
    }
    bool valid() const {
        if (vertices.size() < 2 || vertices.size() > 256 ||
            (!bulges.empty() && bulges.size() != count()))
            return false;
        if (closed && vertices.size() == 2 && bulge(0) == -bulge(1))
            return false;
        for (size_t i = 0; i < count(); i++)
            if (!chord(i).valid() || (bulge(i) != 0 && !curve(i).valid()))
                return false;
        return true;
    }
    Box bounds() const {
        Box box{vertices.front(), vertices.front()};
        for (size_t i = 0; i < count(); ++i) {
            auto b = bulge(i) ? curve(i).bounds() : chord(i).bounds();
            box.include(b.low);
            box.include(b.high);
        }
        return box;
    }
    double distance(Point p) const {
        double d = (vertices[0] - p).norm();
        for (size_t i = 0; i < count(); i++)
            d = std::min(d, bulge(i) ? curve(i).distance(p) : chord(i).distance(p));
        return d;
    }
    double length() const {
        double n = 0;
        for (size_t i = 0; i < count(); i++)
            n += bulge(i) ? curve(i).length() : chord(i).length();
        return n;
    }
    double signedArea() const {
        double total = 0;
        for (size_t i = 0; i < count(); i++) {
            auto [a, b] = chord(i);
            a = a - vertices.front();
            b = b - vertices.front();
            total += a.x * b.y - a.y * b.x;
            if (bulge(i)) {
                auto arc = curve(i);
                total += std::copysign(arc.radius * arc.radius * (arc.sweep - std::sin(arc.sweep)),
                                       bulge(i));
            }
        }
        return total * .5;
    }
};
inline void translate(Polyline &p, Point v) {
    for (auto &a : p.vertices)
        a = a + v;
}
struct Ellipse {
    Point center;
    double rx, ry, angle, startAngle, sweep;
    Point at(double t) const {
        return center + rotated({rx * std::cos(t), ry * std::sin(t)}, angle);
    }
    bool complete() const { return sweep == fullTurn; }
    Box bounds() const {
        Box b{at(startAngle), at(startAngle)};
        b.include(at(startAngle + sweep));
        auto s = std::sin(angle), c = std::cos(angle);
        for (double t : {std::atan2(-ry * s, rx * c), std::atan2(ry * c, rx * s)})
            for (auto x : {t, t + fullTurn / 2})
                if (positiveAngle(x - startAngle) <= sweep)
                    b.include(at(x));
        return b;
    }
    bool valid() const {
        return center.valid() && rx > tolerance(center) && ry > tolerance(center) &&
               std::abs(angle) <= fullTurn && std::abs(startAngle) <= fullTurn && sweep > 0 &&
               sweep <= fullTurn && sweep * std::max(rx, ry) > tolerance(center) &&
               bounds().low.valid() && bounds().high.valid();
    }
    double length() const {
        // Composite Simpson quadrature for elliptic arc length.
        auto speed = [&](double t) { return std::hypot(rx * std::sin(t), ry * std::cos(t)); };
        double sum = speed(startAngle) + speed(startAngle + sweep);
        for (int i = 1; i < 512; i++)
            sum += (i % 2 ? 4 : 2) * speed(startAngle + sweep * i / 512);
        return sum * sweep / 1536;
    }
    // Stationary points of squared distance. In each quadrant, dividing by
    // sin(t) cos(t) gives a function with at most one extremum, where
    // rx*x*tan(t)^3 = -ry*y. Split there to bracket even very close roots.
    std::vector<Point> normals(Point p) const {
        auto q = rotated(p - center, -angle);
        double x = rx * q.x, y = ry * q.y, k = ry * ry - rx * rx;
        auto slope = [&](double t) {
            auto c = std::cos(t), s = std::sin(t);
            return k * s * c + x * s - y * c;
        };
        std::vector<double> cuts{0, fullTurn / 4, fullTurn / 2, 3 * fullTurn / 4, fullTurn};
        if (x && y) {
            double t = std::atan(std::cbrt(-y / x));
            if (t < 0)
                t += fullTurn / 2;
            cuts.push_back(t);
            cuts.push_back(t + fullTurn / 2);
            std::sort(cuts.begin(), cuts.end());
        }
        std::vector<Point> result;
        auto offer = [&](double t) {
            if (t < fullTurn && positiveAngle(t - startAngle) <= sweep)
                result.push_back(at(t));
        };
        for (size_t i = 1; i < cuts.size(); ++i) {
            double lo = cuts[i - 1], hi = cuts[i], f = slope(lo);
            if (std::abs(f) <= 1e-14 * (std::abs(k) + std::abs(x) + std::abs(y)))
                offer(lo);
            if ((f < 0) == (slope(hi) < 0))
                continue;
            for (int j = 0; j < 60; ++j) {
                double mid = (lo + hi) * .5;
                if ((slope(mid) < 0) == (f < 0))
                    lo = mid;
                else
                    hi = mid;
            }
            offer((lo + hi) * .5);
        }
        return result;
    }
    Point nearest(Point p) const {
        Point best = at(startAngle);
        auto check = [&](Point candidate) {
            if ((candidate - p).norm() < (best - p).norm())
                best = candidate;
        };
        check(at(startAngle + sweep));
        for (auto candidate : normals(p))
            check(candidate);
        return best;
    }
    double distance(Point p) const { return (nearest(p) - p).norm(); }
};
inline void translate(Ellipse &e, Point v) { e.center = e.center + v; }
// Clamped, positive-weight, non-uniform rational B-spline.
struct Spline {
    int degree;
    std::vector<Point> controls;
    std::vector<double> weights, knots;
    bool valid() const {
        int n = int(controls.size());
        if (degree < 1 || degree > 7 || n <= degree || n > 128 || int(weights.size()) != n ||
            int(knots.size()) != n + degree + 1)
            return false;
        if (!std::is_sorted(knots.begin(), knots.end()) || knots[degree] >= knots[n])
            return false;
        for (int i = 0; i <= degree; i++)
            if (knots[i] != knots[degree] || knots[n + i] != knots[n])
                return false;
        bool distinct = false;
        for (int i = 0; i < n; i++) {
            if (!controls[i].valid() || weights[i] < 1e-9 || weights[i] > 1e9 ||
                !std::isfinite(weights[i]))
                return false;
            if ((controls[i] - controls[0]).norm() > tolerance(controls[0]))
                distinct = true;
            if (i > 0 && knots[i] >= knots[i + degree])
                return false;
        }
        return distinct;
    }
    Point at(double t) const {
        struct Homogeneous {
            Point value;
            double weight;
        };
        std::array<Homogeneous, 8> d{};
        int n = int(controls.size());
        double u = std::lerp(knots[degree], knots[n], std::clamp(t, 0., 1.));
        int i = std::min(n - 1,
                         int(std::upper_bound(knots.begin(), knots.end(), u) - knots.begin()) - 1);
        for (int j = 0; j <= degree; j++) {
            int k = i - degree + j;
            d[j] = {controls[k] * weights[k], weights[k]};
        }
        for (int r = 1; r <= degree; r++)
            for (int j = degree; j >= r; j--) {
                int k = i - degree + j;
                double alpha = (u - knots[k]) / (knots[k + degree - r + 1] - knots[k]);
                d[j] = {d[j - 1].value * (1 - alpha) + d[j].value * alpha,
                        std::lerp(d[j - 1].weight, d[j].weight, alpha)};
            }
        return d[degree].value * (1 / d[degree].weight);
    }
    Box bounds() const {
        Box b{controls.front(), controls.front()};
        for (auto p : controls)
            b.include(p);
        return b;
    }
    std::vector<Point> sampled(int resolution = 32) const {
        std::vector<Point> pts{controls.front()};
        const double lo = knots[degree], span = knots[controls.size()] - lo;
        for (size_t i = degree; i < controls.size(); i++) {
            if (knots[i + 1] <= knots[i])
                continue;
            for (int j = 1; j <= resolution; j++)
                pts.push_back(
                    at((std::lerp(knots[i], knots[i + 1], double(j) / resolution) - lo) / span));
        }
        return pts;
    }
    double length() const {
        auto pts = sampled(64);
        double len = 0;
        for (size_t i = 1; i < pts.size(); i++)
            len += (pts[i] - pts[i - 1]).norm();
        return len;
    }
    double distance(Point p) const {
        auto pts = sampled();
        double best = (p - pts.front()).norm();
        for (size_t i = 1; i < pts.size(); i++) {
            Line l{pts[i - 1], pts[i]};
            if (l.valid())
                best = std::min(best, l.distance(p));
        }
        return best;
    }
};
inline void translate(Spline &s, Point delta) {
    for (auto &p : s.controls)
        p = p + delta;
}
struct HatchFamily {
    double angle;
    Point origin;
    double spacing;
};
struct Annotation {
    std::string type, text;
    std::string family, align = "left", symbol = "none", prefix, suffix, overrideText;
    std::vector<Point> tips;
    int precision = 3;
    bool alternate = false, mask = false, limits = false, comma = false;
    std::string arrowType = "open";
    double rotation = 0, axis = 0, plus = 0, minus = 0, arrow = 2.5;
    double spacing = 3, angle = fullTurn / 8;
    std::string pat;
    std::vector<HatchFamily> families;
    Point origin{};
    bool literal() const { return type == "text" || type == "leader"; }
    bool dimension() const {
        return !literal() && type != "hatch" && type != "centerMark" && type != "holeCallout";
    }
    Point position;
    double height = 3;
    int source = 0, reference = 0, vertex = 0;
    bool angular() const { return type == "angular" || type == "angle"; }
    bool chain() const { return type == "continued" || type == "baseline"; }
    std::vector<int> holes, boundary;
    std::shared_ptr<const Polyline> outline;
    // Derived fields refreshed from referenced IDs before a patch is committed.
    bool orphan = false;
    Point a, b;
    double value = 0;
    bool valid() const {
        return position.valid() && height > 1e-8 && height <= 1e5 &&
               (literal() ? !text.empty() : source > 0) &&
               std::all_of(tips.begin(), tips.end(), [](Point v) { return v.valid(); });
    }
    Box bounds() const {
        Box box{position, position};
        for (auto v : tips)
            box.include(v);
        if (type != "hatch" && type != "centerMark") {
            auto width =
                height * double(text.empty() ? 16 + prefix.size() + suffix.size() : text.size());
            double left = align == "left" ? 0 : align == "right" ? -width : -width * .5;
            auto depth = height * 1.2 * std::count(text.begin(), text.end(), '\n');
            for (double x : {left, left + width})
                for (double y : {-depth, height * 1.5})
                    box.include(position + rotated({x, y}, rotation));
        }
        if (source && !orphan) {
            box.include(a);
            box.include(b);
        }
        return box;
    }
    double distance(Point p) const { return (p - position).norm(); }
    double length() const { return 0; }
};
inline void translate(Annotation &mark, Point v) {
    mark.position = mark.position + v;
    for (auto &t : mark.tips)
        t = t + v;
    if (mark.type == "hatch")
        mark.origin = mark.origin + v;
}
struct Construction {
    Point start, end;
    bool ray;
    bool valid() const { return Line{start, end}.valid(); }
    // Conservative index cell spanning the supported model domain. Clip before use.
    Box bounds() const { return {{-1e9, -1e9}, {1e9, 1e9}}; }
    double length() const { return std::numeric_limits<double>::infinity(); }
    Point nearest(Point p) const {
        auto d = end - start;
        auto t = (p - start).dot(d) / d.dot(d);
        return start + d * (ray ? std::max(0., t) : t);
    }
    double distance(Point p) const { return (nearest(p) - p).norm(); }
    std::optional<Line> clip(Box b) const {
        auto d = end - start;
        double high = length(), low = ray ? 0 : -high;
        auto axis = [&](double x, double delta, double a, double z) {
            if (delta == 0)
                return x >= a && x <= z;
            auto i = (a - x) / delta, j = (z - x) / delta;
            low = std::max(low, std::min(i, j));
            high = std::min(high, std::max(i, j));
            return high >= low;
        };
        if (!axis(start.x, d.x, b.low.x, b.high.x) || !axis(start.y, d.y, b.low.y, b.high.y))
            return {};
        return Line{start + d * low, start + d * high};
    }
};
inline void translate(Construction &c, Point p) {
    c.start = c.start + p;
    c.end = c.end + p;
}
struct BlockContents;
struct Block {
    std::string name;
    Point position;
    double angle = 0, scale = 1;
    std::shared_ptr<const BlockContents> resolved;
    std::map<std::string, std::string> attributes;
    bool valid() const {
        return !name.empty() && position.valid() && std::abs(angle) <= fullTurn && scale > 0 &&
               scale <= 1e6;
    }
    Box bounds() const;
    double distance(Point p) const;
    double length() const;
};
inline void translate(Block &b, Point delta) {
    b.position = b.position + delta;
    b.resolved.reset();
}
using Shape = std::variant<Line, Circle, Rectangle, Node, Arc, Polyline, Ellipse, Spline,
                           Annotation, Construction, Block>;
struct BlockContents {
    size_t expansionCost = 0;
    std::vector<Shape> parts;
    Box box{};
    double length = 0;
};
inline Box Block::bounds() const { return resolved ? resolved->box : Box{position, position}; }
inline double Block::distance(Point p) const {
    double d = (p - position).norm();
    if (resolved)
        for (auto &part : resolved->parts)
            d = std::min(d, std::visit([&](auto &s) { return s.distance(p); }, part));
    return d;
}
inline double Block::length() const { return resolved ? resolved->length : 0; }
inline void translate(Line &line, Point delta) {
    line.start = line.start + delta;
    line.end = line.end + delta;
}
inline void translate(Node &node, Point delta) { node.position = node.position + delta; }
inline void translate(Rectangle &rect, Point delta) {
    rect.low = rect.low + delta;
    rect.high = rect.high + delta;
}
inline void translate(Circle &circle, Point delta) { circle.center = circle.center + delta; }
inline void translate(Arc &arc, Point delta) { arc.center = arc.center + delta; }
inline std::vector<Point> features(const Shape &shape) {
    if (auto b = std::get_if<Block>(&shape))
        return {b->position};
    if (auto c = std::get_if<Construction>(&shape))
        return {c->start, c->end};
    if (auto a = std::get_if<Annotation>(&shape))
        return {a->position};
    if (auto l = std::get_if<Line>(&shape))
        return {l->start, l->end, (l->start + l->end) * 0.5};
    if (auto c = std::get_if<Circle>(&shape)) {
        auto p = c->center;
        double r = c->radius;
        return {p, p + Point{r, 0}, p + Point{0, r}, p - Point{r, 0}, p - Point{0, r}};
    }
    if (auto node = std::get_if<Node>(&shape))
        return {node->position};
    if (auto arc = std::get_if<Arc>(&shape))
        return {arc->start(), arc->end(), arc->center, arc->at(arc->startAngle + arc->sweep / 2)};
    if (auto poly = std::get_if<Polyline>(&shape)) {
        auto result = poly->vertices;
        for (size_t i = 0; i < poly->count(); i++) {
            if (poly->bulge(i)) {
                auto arc = poly->curve(i);
                result.push_back(arc.center);
                result.push_back(arc.at(arc.startAngle + arc.sweep / 2));
            } else
                result.push_back((poly->chord(i).start + poly->chord(i).end) * .5);
        }
        return result;
    }
    if (auto s = std::get_if<Spline>(&shape))
        return {s->controls.front(), s->at(.5), s->controls.back()};
    if (auto ellipse = std::get_if<Ellipse>(&shape)) {
        std::vector<Point> result{ellipse->center, ellipse->at(ellipse->startAngle),
                                  ellipse->at(ellipse->startAngle + ellipse->sweep)};
        for (int i = 0; i < 4; i++) {
            double t = fullTurn * i / 4;
            if (positiveAngle(t - ellipse->startAngle) <= ellipse->sweep)
                result.push_back(ellipse->at(t));
        }
        return result;
    }
    auto v = std::get<Rectangle>(shape).vertices();
    std::vector<Point> result(v.begin(), v.end());
    for (int i = 0; i < 4; i++)
        result.push_back((v[i] + v[(i + 1) % 4]) * 0.5);
    result.push_back((v[0] + v[2]) * 0.5);
    return result;
}
inline Box bounds(const Shape &shape) {
    return std::visit([](const auto &s) { return s.bounds(); }, shape);
}
} // namespace cad
