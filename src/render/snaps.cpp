#include "canvas.h"
#include "geometry/picking.h"
namespace cad {
Point Canvas::constrained(Point p) {
    if (tool.isEmpty() && !grip)
        return p;
    auto frame = service.model().drafting().frame();
    auto align = [&](Point v) {
        if (!first || (!ortho && !polarTrack))
            return v;
        auto delta = rotated(v - *first, -frame.angle);
        double step = fullTurn / (ortho ? 4 : 8);
        auto axis = rotated({1, 0}, std::round(std::atan2(delta.y, delta.x) / step) * step);
        return *first + frame.vector(axis * delta.dot(axis));
    };
    raw = p;
    auto held = marker;
    marker.reset();
    candidates.clear();
    auto enabled = [&](const QString &key) {
        return overrideMode.isEmpty() ? snap && modes.value(key) : key == overrideMode;
    };
    auto offer = [&](QString kind, Point v) {
        if (!enabled(kind) || !v.valid() || (align(v) - v).norm() > tolerance(v))
            return;
        auto distance = (p - v).norm() * scale;
        bool retained = held && held->name == kind && (held->point - v).norm() < tolerance(v);
        if (distance > aperture + (retained ? 2 : 0))
            return;
        double score = distance - (retained ? 1.5 : 0);
        if (kind == "Nearest" || kind == "Extension" || kind == "Parallel")
            score += aperture;
        if (candidates.size() < 512)
            candidates.push_back({kind, v, score});
    };
    if (snap || !overrideMode.isEmpty()) {
        Point r{(aperture + 2) / scale, (aperture + 2) / scale};
        Box zone{p - r, p + r};
        auto &model = service.model();
        if (trackRevision != model.revision()) {
            tracking.reset();
            trackRevision = model.revision();
        }
        std::vector<Shape> nearby;
        auto radial = [&](Circle c, const Arc *arc) {
            auto onArc = [&](Point v) { return !arc || arc->distance(v) <= tolerance(v); };
            if (!arc)
                offer("Center", c.center);
            for (int j = 0; j < 4; ++j) {
                auto q = c.center + rotated({c.radius, 0}, j * fullTurn / 4);
                if (onArc(q))
                    offer("Quadrant", q);
            }
            auto foot = [&](Point base, QString kind) {
                auto v = base - c.center;
                if (v.norm() <= tolerance(base))
                    return;
                auto q = c.center + v * (c.radius / v.norm());
                if (onArc(q))
                    offer(kind, q);
                if (kind == "Perpendicular") {
                    auto other = c.center * 2 - q;
                    if (onArc(other))
                        offer(kind, other);
                }
            };
            foot(p, "Nearest");
            if (first) {
                foot(*first, "Perpendicular");
                for (auto v : tangencies(*first, c))
                    if (onArc(v))
                        offer("Tangent", v);
            }
        };
        for (auto i : model.nearFeatures(zone)) {
            auto &e = model.entities()[i];
            if (!shown(e) || (grip && grip->id == e.id))
                continue;
            if (auto b = std::get_if<Block>(&e.shape))
                offer("Insertion", b->position);
            if (auto n = std::get_if<Node>(&e.shape))
                offer("Node", n->position);
            if (auto a = std::get_if<Annotation>(&e.shape))
                offer("Insertion", a->position);
            if (auto s = std::get_if<Spline>(&e.shape)) {
                offer("Endpoint", s->controls.front());
                offer("Endpoint", s->controls.back());
                offer("Midpoint", s->at(.5));
            }
            if (auto ellipse = std::get_if<Ellipse>(&e.shape)) {
                offer("Center", ellipse->center);
                if (enabled("Nearest"))
                    offer("Nearest", ellipse->nearest(p));
                if (first && enabled("Perpendicular"))
                    for (auto q : ellipse->normals(*first))
                        offer("Perpendicular", q);
                if (first && enabled("Tangent")) {
                    auto q = rotated(*first - ellipse->center, -ellipse->angle);
                    for (auto t :
                         tangencies({q.x / ellipse->rx, q.y / ellipse->ry}, Circle{{0, 0}, 1})) {
                        auto u = std::atan2(t.y, t.x);
                        if (positiveAngle(u - ellipse->startAngle) <= ellipse->sweep)
                            offer("Tangent", ellipse->at(u));
                    }
                }
                if (!ellipse->complete())
                    for (double t : {0., ellipse->sweep})
                        offer("Endpoint", ellipse->at(ellipse->startAngle + t));
                for (int j = 0; j < 4; ++j) {
                    double t = fullTurn * j / 4;
                    if (positiveAngle(t - ellipse->startAngle) <= ellipse->sweep)
                        offer("Quadrant", ellipse->at(t));
                }
            }
            if (auto path = std::get_if<Polyline>(&e.shape); path && path->closed) {
                if (auto c = centroid(*path))
                    offer("Geometric center", *c);
            }
            if (auto rect = std::get_if<Rectangle>(&e.shape))
                offer("Geometric center", (rect->low + rect->high) * .5);
            auto guide = std::get_if<Construction>(&e.shape);
            if (guide)
                offer("Endpoint", guide->start);
            for (auto &edge : intersectionEdges(e.shape)) {
                if (auto a = std::get_if<Arc>(&edge)) {
                    offer("Endpoint", a->start());
                    offer("Endpoint", a->end());
                    offer("Center", a->center);
                    offer("Midpoint", a->at(a->startAngle + a->sweep / 2));
                    radial({a->center, a->radius}, a);
                }
                if (auto circle = std::get_if<Circle>(&edge))
                    radial(*circle, nullptr);
                if (auto l = std::get_if<Line>(&edge)) {
                    if (!guide) {
                        offer("Endpoint", l->start);
                        offer("Endpoint", l->end);
                        offer("Midpoint", (l->start + l->end) * .5);
                    }
                    auto v = l->end - l->start;
                    auto foot = [&](Point base, QString kind) {
                        double t = (base - l->start).dot(v) / v.dot(v);
                        if (t >= 0 && t <= 1)
                            offer(kind, l->start + v * t);
                    };
                    foot(p, "Nearest");
                    if (first)
                        foot(*first, "Perpendicular");
                    if (l->distance(p) * scale <= aperture)
                        tracking = *l;
                }
                if (enabled("Intersection") && nearby.size() < 64 && bounds(edge).overlaps(zone)) {
                    for (auto &other : nearby)
                        for (auto q : edgeIntersection(edge, other).points)
                            offer("Intersection", q);
                    nearby.push_back(edge);
                }
            }
        }
        if (tracking) {
            auto v = tracking->end - tracking->start;
            auto t = (p - tracking->start).dot(v) / v.dot(v);
            if (t < 0 || t > 1)
                offer("Extension", tracking->start + v * t);
            if (first)
                offer("Parallel", *first + v * ((p - *first).dot(v) / v.dot(v)));
        }
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](auto &a, auto &b) { return a.score < b.score; });
        std::vector<Snap> unique;
        for (auto &candidate : candidates) {
            if (std::none_of(unique.begin(), unique.end(), [&](auto &s) {
                    return (candidate.point - s.point).norm() < tolerance(s.point);
                }))
                unique.push_back(candidate);
            if (unique.size() == 32)
                break;
        }
        candidates = std::move(unique);
        if (!candidates.empty()) {
            marker = candidates.front();
            if (cycled && (p - cycleStart).norm() * scale <= 3) {
                for (auto &s : candidates)
                    if ((s.point - *cycled).norm() < tolerance(*cycled))
                        marker = s;
            } else
                cycled.reset();
            return marker->point;
        }
    }
    if (gridSnap && overrideMode.isEmpty()) {
        double spacing = std::pow(10., std::ceil(std::log10(18. / scale)));
        auto q = frame.local(p);
        p = frame.world({std::round(q.x / spacing) * spacing, std::round(q.y / spacing) * spacing});
    }
    return align(p);
}
void Canvas::nextSnap() {
    if (tool.isEmpty() && !grip) {
        cycle();
        return;
    }
    if (!marker || candidates.empty())
        return;
    auto it = std::find_if(candidates.begin(), candidates.end(), [&](auto &s) {
        return (marker->point - s.point).norm() < tolerance(s.point);
    });
    if (it == candidates.end() || ++it == candidates.end())
        it = candidates.begin();
    marker = *it;
    cursor = marker->point;
    cycled = cursor;
    cycleStart = raw;
    changed();
    update();
}
} // namespace cad
