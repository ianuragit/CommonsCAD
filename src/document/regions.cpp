#include "association.h"
#include "geometry/contours.h"
namespace cad {
namespace {
struct Loop {
    std::vector<Shape> sides;
    Point witness;
    double area;
    // Cross each monotone span with a half-open horizontal ray. Splitting at
    // extrema keeps horizontal tangencies from changing the parity.
    bool contains(Point p) const {
        bool odd = false;
        for (auto &s : sides) {
            if (auto c = std::get_if<Circle>(&s))
                return (p - c->center).norm() < c->radius;
            if (auto l = std::get_if<Line>(&s)) {
                auto [a, b] = *l;
                if ((a.y > p.y) != (b.y > p.y) &&
                    a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y) > p.x)
                    odd = !odd;
            } else {
                auto &a = std::get<Arc>(s);
                std::vector<double> t{0, a.sweep};
                for (double angle : {fullTurn / 4, 3 * fullTurn / 4}) {
                    auto cut = positiveAngle(angle - a.startAngle);
                    if (cut > 0 && cut < a.sweep)
                        t.push_back(cut);
                }
                std::sort(t.begin(), t.end());
                for (size_t i = 1; i < t.size(); ++i) {
                    double lo = a.startAngle + t[i - 1], hi = a.startAngle + t[i];
                    if ((a.at(lo).y > p.y) == (a.at(hi).y > p.y))
                        continue;
                    double dy = std::abs(p.y - a.center.y);
                    auto dx = std::sqrt(std::max(0., (a.radius - dy) * (a.radius + dy)));
                    if (a.center.x + std::copysign(dx, std::cos((lo + hi) * .5)) > p.x)
                        odd = !odd;
                }
            }
        }
        return odd;
    }
};
std::optional<Loop> contour(const Shape &s) {
    if (auto c = std::get_if<Circle>(&s))
        return Loop{{*c}, c->center + Point{c->radius, 0}, c->area()};
    if (auto r = std::get_if<Rectangle>(&s))
        return Loop{edges(*r), r->low, r->area()};
    if (auto p = std::get_if<Polyline>(&s);
        p && p->closed && simplePath(*p) && std::abs(p->signedArea()) > 1e-12)
        return Loop{edges(*p), p->vertices.front(), std::abs(p->signedArea())};
    return {};
}
} // namespace
bool region(const Shape &outer, const std::vector<int> &holes, const Lookup &lookup, double &area) {
    auto root = contour(outer);
    if (!root)
        return false;
    size_t count = root->sides.size();
    std::vector<Loop> loops;
    for (int id : holes) {
        auto target = lookup(id);
        if (!target)
            return false;
        auto loop = contour(target->shape);
        if (!loop || !root->contains(loop->witness))
            return false;
        count += loop->sides.size();
        if (count > 1024)
            return false;
        loops.push_back(std::move(*loop));
    }
    auto crosses = [](const Loop &a, const Loop &b) {
        for (auto &u : a.sides)
            for (auto &v : b.sides) {
                auto hit = edgeIntersection(u, v);
                if (hit.overlap || !hit.points.empty())
                    return true;
            }
        return false;
    };
    area = root->area;
    for (size_t i = 0; i < loops.size(); ++i) {
        auto &loop = loops[i];
        if (crosses(*root, loop) || loop.contains(root->witness))
            return false;
        bool subtract = true;
        for (size_t j = 0; j < loops.size(); ++j)
            if (j != i) {
                if (j < i && crosses(loop, loops[j]))
                    return false;
                if (loops[j].contains(loop.witness))
                    subtract = !subtract;
            }
        area += subtract ? -loop.area : loop.area;
    }
    return area > 0;
}
} // namespace cad
