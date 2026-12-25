#include "edit.h"
#include "geometry/contours.h"
namespace cad {
static void resizeEdge(Shape &target, const Shape &boundary, bool start, bool trim) {
    auto limits = edges(boundary);
    require(!limits.empty(), "other", "UNSUPPORTED_ENTITY");
    if (auto poly = std::get_if<Polyline>(&target); poly && !poly->closed) {
        auto i = start ? 0 : poly->count() - 1;
        auto k = poly->bulge(i);
        Shape segment = k ? Shape{poly->curve(i)} : Shape{poly->chord(i)};
        resizeEdge(segment, boundary, k < 0 ? !start : start, trim);
        auto &p = start ? poly->vertices.front() : poly->vertices.back();
        if (auto a = std::get_if<Arc>(&segment)) {
            p = (k < 0 ? !start : start) ? a->start() : a->end();
            poly->bulges[i] = std::copysign(std::tan(a->sweep / 4), k);
        } else
            p = start ? std::get<Line>(segment).start : std::get<Line>(segment).end;
        require(poly->valid(), "entity", "DEGENERATE_GEOMETRY");
        return;
    }
    auto l = std::get_if<Line>(&target);
    auto a = std::get_if<Arc>(&target);
    require(l || a, "entity", "UNSUPPORTED_ENTITY");
    Shape locus;
    Point base, direction;
    if (l) {
        base = start ? l->start : l->end;
        auto other = start ? l->end : l->start;
        direction = (other - base) * (1 / l->length());
        if (trim)
            locus = *l;
        else {
            auto far = Construction{base, base - direction, true}.clip({{-1e9, -1e9}, {1e9, 1e9}});
            require(far && far->valid(), "entity", "DEGENERATE_GEOMETRY");
            locus = *far;
        }
    } else {
        base = start ? a->start() : a->end();
        locus = Circle{a->center, a->radius};
    }
    double best = std::numeric_limits<double>::infinity();
    for (auto &edge : limits) {
        auto hits = edgeIntersection(locus, edge);
        require(!hits.overlap, "other", "DEGENERATE_GEOMETRY");
        for (auto p : hits.points) {
            if ((p - base).norm() <= tolerance(base))
                continue;
            if (l) {
                double step = (p - base).dot(direction) * (trim ? 1 : -1);
                if (step > 0 && (!trim || step < l->length() - tolerance(p)))
                    best = std::min(best, step);
            } else {
                auto v = p - a->center;
                double delta = std::atan2(v.y, v.x) - (a->startAngle + (start ? 0 : a->sweep));
                auto amount = positiveAngle(start == trim ? delta : -delta);
                if (amount < (trim ? a->sweep : fullTurn - a->sweep))
                    best = std::min(best, amount);
            }
        }
    }
    require(std::isfinite(best), "other", "DEGENERATE_GEOMETRY");
    double change = trim ? best : -best;
    if (l) {
        (start ? l->start : l->end) = base + direction * change;
        require(l->valid(), "entity", "DEGENERATE_GEOMETRY");
    } else {
        if (start)
            a->startAngle = positiveAngle(a->startAngle + change);
        a->sweep -= change;
        require(a->valid(), "entity", "DEGENERATE_GEOMETRY");
    }
}
static Polyline path(const Shape &shape) {
    if (auto l = std::get_if<Line>(&shape))
        return {{l->start, l->end}, {0}, false};
    if (auto a = std::get_if<Arc>(&shape))
        return {{a->start(), a->end()}, {std::tan(a->sweep / 4)}, false};
    auto p = std::get_if<Polyline>(&shape);
    require(p && !p->closed, "entity", "UNSUPPORTED_ENTITY");
    auto result = *p;
    result.bulges.resize(result.count());
    return result;
}
static void reversePath(Polyline &p) {
    std::reverse(p.vertices.begin(), p.vertices.end());
    std::reverse(p.bulges.begin(), p.bulges.end());
    for (auto &k : p.bulges)
        k = -k;
}
static Polyline joinPath(Polyline a, Polyline b) {
    auto close = [](Point p, Point q) { return (p - q).norm() <= tolerance(p); };
    if (!close(a.vertices.back(), b.vertices.front()) &&
        !close(a.vertices.back(), b.vertices.back()))
        reversePath(a);
    if (!close(a.vertices.back(), b.vertices.front()))
        reversePath(b);
    require(close(a.vertices.back(), b.vertices.front()), "other", "DISCONNECTED");
    a.vertices.insert(a.vertices.end(), b.vertices.begin() + 1, b.vertices.end());
    a.bulges.insert(a.bulges.end(), b.bulges.begin(), b.bulges.end());
    if (close(a.vertices.front(), a.vertices.back())) {
        a.closed = true;
        a.vertices.pop_back();
    }
    require(a.valid(), "other", "DEGENERATE_GEOMETRY");
    return a;
}

EditResult corner(Entity &first, Entity &second, QString name, const Obj &args) {
    if (name == "modify.tangentFillet") {
        auto r = args["radius"].toDouble();
        require(r > 1e-8, "radius", "DEGENERATE_GEOMETRY");
        auto choices = tangentBlends(first.shape, second.shape, r);
        size_t i = args["solution"].toInt();
        require(i < choices.size(), "solution", "DEGENERATE_GEOMETRY");
        return {{{0, choices.at(i), first.layer}}, false};
    }
    if (name == "modify.trim" && std::holds_alternative<Circle>(first.shape)) {
        require(args.contains("pick"), "pick", "MISSING_ARGUMENT");
        auto kept = trimCircle(std::get<Circle>(first.shape), second.shape, point(args["pick"]));
        require(bool(kept), "pick", "DEGENERATE_GEOMETRY");
        first.shape = *kept;
        return {};
    }
    if (name == "modify.trim" || name == "modify.extend") {
        resizeEdge(first.shape, second.shape, args["firstEnd"] == "start", name == "modify.trim");
        return {};
    }
    if (name == "modify.join") {
        auto joined = joinPath(path(first.shape), path(second.shape));
        return {{{0, joined, first.layer}}, false};
    }
    auto a = std::get_if<Line>(&first.shape), b = std::get_if<Line>(&second.shape);
    require(a && b, "entity", "UNSUPPORTED_ENTITY");
    auto r = a->end - a->start, s = b->end - b->start;
    double det = cross(r, s);
    require(std::abs(det) > 1e-12 * r.norm() * s.norm(), "other", "DEGENERATE_GEOMETRY");
    auto d = b->start - a->start;
    double ta = cross(d, s) / det;
    auto vertex = a->start + r * ta;
    require(vertex.valid(), "other", "DEGENERATE_GEOMETRY");
    auto &endA = args["firstEnd"] == "start" ? a->start : a->end;
    auto fixedA = args["firstEnd"] == "start" ? a->end : a->start;
    auto &endB = args["secondEnd"] == "start" ? b->start : b->end;
    auto fixedB = args["secondEnd"] == "start" ? b->end : b->start;
    auto u = fixedA - vertex, v = fixedB - vertex;
    double lu = u.norm(), lv = v.norm();
    require(std::min(lu, lv) > tolerance(vertex), "endpoints", "DEGENERATE_GEOMETRY");
    u = u * (1 / lu);
    v = v * (1 / lv);
    auto half = std::atan2(std::abs(cross(u, v)), u.dot(v)) * .5;
    bool fillet = name == "modify.fillet";
    double radius = args["radius"].toDouble();
    double da = fillet ? radius / std::tan(half) : args["firstDistance"].toDouble();
    double db = fillet ? da : args["secondDistance"].toDouble();
    require(da > 0 && db > 0 && da < lu && db < lv, "setback", "DEGENERATE_GEOMETRY");
    endA = vertex + u * da;
    endB = vertex + v * db;
    Shape link = Line{endA, endB};
    if (fillet) {
        auto bisector = u + v;
        Point center = vertex + bisector * (radius / (bisector.norm() * std::sin(half)));
        auto arc = Arc::fromDirections(center, endA, endB);
        if (arc.sweep > fullTurn * .5)
            arc = Arc::fromDirections(center, endB, endA);
        link = arc;
    }
    require(a->valid() && b->valid() && std::visit([](const auto &s) { return s.valid(); }, link),
            "setback", "DEGENERATE_GEOMETRY");
    return {{{0, link, first.layer}}, true};
}
} // namespace cad
