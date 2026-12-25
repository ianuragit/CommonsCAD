#include "geometry.h"
#include "geometry/intersections.h"
namespace cad {
Shape profile(QString name, const Obj &args) {
    auto pt = [&](const char *field) { return point(args[field]); };
    auto num = [&](const char *field) { return args[field].toDouble(); };
    Point a = pt("start"), b = pt("end"), center = pt("center");
    auto radius = num("radius"), angle = num("angle"), w = num("width");
    if (name == "draw.ray" || name == "draw.xline")
        return Construction{a, b, name == "draw.ray"};
    if (name == "draw.tangentCircle") {
        Circle left{pt("first"), num("firstRadius")}, right{pt("second"), num("secondRadius")};
        require(left.valid() && right.valid() && radius > 0, "radius", "DEGENERATE_GEOMETRY");
        left.radius += radius;
        right.radius += radius;
        auto hits = intersect(left, right);
        require(!hits.points.empty(), "radius", "DEGENERATE_GEOMETRY");
        auto p = hits.points.front();
        if (hits.points.size() > 1 && (normal(right.center - left.center).dot(p - left.center) >
                                       0) != (args["side"] == "left"))
            p = hits.points.back();
        return Circle{p, radius};
    }
    if (name == "draw.spline" || name == "draw.bezier") {
        Spline curve{};
        for (auto p : args["controls"].toArray())
            curve.controls.push_back(point(p));
        if (name == "draw.bezier") {
            auto count = curve.controls.size();
            curve.degree = int(count) - 1;
            curve.knots.resize(count);
            curve.knots.resize(count * 2, 1);
            curve.weights.resize(count, 1);
        } else {
            curve.degree = args["degree"].toInt();
            for (auto w : args["weights"].toArray())
                curve.weights.push_back(w.toDouble());
            for (auto k : args["knots"].toArray())
                curve.knots.push_back(k.toDouble());
        }
        return curve;
    }
    if (name == "draw.fit") {
        std::vector<Point> pts;
        for (auto value : args["points"].toArray())
            pts.push_back(point(value));
        Spline curve{};
        curve.degree = 3;
        curve.controls.push_back(pts.front());
        curve.knots.resize(4);
        for (size_t i = 0; i + 1 < pts.size(); i++) {
            auto start = pts[i], end = pts[i + 1];
            require(Line{start, end}.valid(), "points", "DEGENERATE_GEOMETRY");
            auto t0 = i ? (end - pts[i - 1]) * .5 : end - start;
            auto t1 = i + 2 < pts.size() ? (pts[i + 2] - start) * .5 : end - start;
            curve.controls.insert(curve.controls.end(),
                                  {start + t0 * (1. / 3), end - t1 * (1. / 3), end});
            curve.knots.insert(curve.knots.end(), 3, double(i + 1));
        }
        curve.knots.push_back(double(pts.size() - 1));
        curve.weights.resize(curve.controls.size(), 1);
        return curve;
    }
    if (name == "draw.polyline") {
        Polyline path;
        for (auto value : args["vertices"].toArray())
            path.vertices.push_back(point(value));
        for (auto value : args["bulges"].toArray())
            path.bulges.push_back(value.toDouble());
        path.closed = args["closed"].toBool();
        return path;
    }
    if (name == "draw.ellipse")
        return Ellipse{center, num("rx"), num("ry"), angle, num("startAngle"), num("sweep")};
    if (name == "draw.polarLine") {
        require(num("length") > 0, "length", "DEGENERATE_GEOMETRY");
        return Line{a, a + rotated({num("length"), 0}, angle)};
    }
    if (name == "draw.directed") {
        auto v = pt("to") - pt("from");
        require(v.norm() > 1e-8, "to", "DEGENERATE_GEOMETRY");
        if (args["direction"] == "perpendicular")
            v = normal(v);
        return Line{a, a + v * (num("length") / v.norm())};
    }
    if (name == "draw.tangent") {
        require(Circle{center, radius}.valid(), "radius", "DEGENERATE_GEOMETRY");
        auto options = tangencies(a, {center, radius});
        require(!options.empty(), "start", "DEGENERATE_GEOMETRY");
        return Line{a, options[args["side"] == "left" ? 1 : 0]};
    }
    if (name == "draw.diameter")
        return Circle{center, num("diameter") / 2};
    if (name == "draw.twoPoint")
        return Circle{(a + b) * .5, (a - b).norm() / 2};
    if (name == "draw.threePoint" || name == "draw.threePointArc") {
        auto u = pt("through") - a, v = b - a;
        auto det = cross(u, v);
        require(std::abs(det) > 1e-12 * u.norm() * v.norm(), "through", "DEGENERATE_GEOMETRY");
        center = a + (normal(u) * v.dot(v) - normal(v) * u.dot(u)) * (.5 / det);
        if (name == "draw.threePoint")
            return Circle{center, (center - a).norm()};
        return det > 0 ? Arc::fromDirections(center, a, b) : Arc::fromDirections(center, b, a);
    }
    if (name == "draw.radiusArc") {
        auto d = (b - a).norm();
        require(d > 1e-8 && radius >= d / 2, "radius", "DEGENERATE_GEOMETRY");
        center =
            (a + b) * .5 + normal(b - a) * ((args["centerSide"] == "left" ? 1 : -1) *
                                            std::sqrt((radius - d / 2) * (radius + d / 2)) / d);
        return Arc::fromDirections(center, a, b);
    }
    Polyline path;
    path.closed = true;
    if (name == "draw.polygon") {
        int count = args["sides"].toInt();
        require(radius > 0, "radius", "DEGENERATE_GEOMETRY");
        if (args["radiusTo"] == "side")
            radius /= std::cos(std::numbers::pi / count);
        for (int i = 0; i < count; i++)
            path.vertices.push_back(center + rotated({radius, 0}, angle + fullTurn * i / count));
    } else if (name == "draw.slot") {
        require(w > 0 && Line{a, b}.valid(), "width", "DEGENERATE_GEOMETRY");
        Point v = normal(b - a) * (w / (2 * (b - a).norm()));
        path.vertices = {a - v, b - v, b + v, a + v};
        path.bulges = {0, 1, 0, 1};
    } else if (name == "draw.profile") {
        double h = num("height"), r = num("size");
        require(w > 0 && h > 0, "width", "DEGENERATE_GEOMETRY");
        if (args["corner"] == "square")
            path.vertices = {{0, 0}, {w, 0}, {w, h}, {0, h}};
        else {
            require(r > 0 && 2 * r < std::min(w, h), "size", "DEGENERATE_GEOMETRY");
            path.vertices = {{r, 0},     {w - r, 0}, {w, r},     {w, h - r},
                             {w - r, h}, {r, h},     {0, h - r}, {0, r}};
            if (args["corner"] == "round") {
                double k = std::tan(fullTurn / 16);
                path.bulges = {0, k, 0, k, 0, k, 0, k};
            }
        }
        for (auto &vertex : path.vertices)
            vertex = pt("origin") + rotated(vertex, angle);
    } else
        throw Failure{"UNKNOWN_COMMAND", "command"};
    return path;
}
} // namespace cad
