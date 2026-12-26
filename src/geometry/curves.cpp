#include "curves.h"
namespace cad {
namespace {
// Insert a knot once in homogeneous coordinates. Work backwards so the
// two controls used to interpolate the next point are still the originals.
void insert(Spline &s, double u, int last, int multiplicity) {
    const int p = s.degree, end = last - multiplicity;
    s.controls.insert(s.controls.begin() + end + 1, s.controls[end]);
    s.weights.insert(s.weights.begin() + end + 1, s.weights[end]);
    for (int i = end; i > last - p; --i) {
        double t = (u - s.knots[i]) / (s.knots[i + p] - s.knots[i]);
        double a = (1 - t) * s.weights[i - 1], b = t * s.weights[i];
        s.controls[i] = (s.controls[i - 1] * a + s.controls[i] * b) * (1 / (a + b));
        s.weights[i] = std::lerp(s.weights[i - 1], s.weights[i], t);
    }
    s.knots.insert(s.knots.begin() + last + 1, u);
}
int refine(Spline &s, double u) {
    auto [lo, hi] = std::equal_range(s.knots.begin(), s.knots.end(), u);
    int last = int(hi - s.knots.begin()) - 1, n = int(hi - lo);
    for (; n < s.degree; ++n)
        insert(s, u, last++, n);
    return last - s.degree;
}
// Project homogeneous controls onto a line normal. On each Bezier span
// the signed-distance numerator is a Bernstein polynomial of degree <= 7.
// Critical points partition it into monotone intervals, including tangencies.
using Coeff = std::array<double, 8>;
double value(Coeff c, int p, double t) {
    for (; p > 0; --p)
        for (int i = 0; i < p; ++i)
            c[i] = std::lerp(c[i], c[i + 1], t);
    return c[0];
}
std::vector<double> roots(Coeff c, int p) {
    if (p == 0)
        return {};
    Coeff derivative{};
    double norm = std::abs(c[0]);
    for (int i = 0; i < p; ++i) {
        norm = std::max(norm, std::abs(c[i + 1]));
        derivative[i] = c[i + 1] - c[i];
    }
    if (!norm)
        return {};
    auto cuts = roots(derivative, p - 1);
    cuts.push_back(1);
    std::vector<double> result;
    double a = 0, fa = c[0];
    if (fa == 0)
        result.push_back(0);
    for (double b : cuts) {
        if (b <= a)
            continue;
        double fb = value(c, p, b);
        if ((fa < 0 && fb > 0) || (fa > 0 && fb < 0)) {
            double lo = a, hi = b;
            for (int n = 0; n < 64; ++n) {
                const double t = (lo + hi) / 2;
                auto f = value(c, p, t);
                if (f == 0) {
                    lo = hi = t;
                    break;
                }
                if ((f < 0) == (fa < 0))
                    lo = t;
                else
                    hi = t;
            }
            result.push_back((lo + hi) / 2);
        }
        if (std::abs(fb) <= 32 * std::numeric_limits<double>::epsilon() * norm)
            result.push_back(b);
        a = b;
        fa = fb;
    }
    return result;
}
void offer(Intersection &out, Line l, Point q) {
    if (l.distance(q) > tolerance(q))
        return;
    for (auto p : out.points)
        if ((p - q).norm() <= tolerance(q))
            return;
    out.points.push_back(q);
}
} // namespace
std::optional<std::pair<Spline, Spline>> splitSpline(Spline s, double fraction) {
    if (!s.valid() || !(fraction > 0 && fraction < 1))
        return {};
    const double u = std::lerp(s.knots.front(), s.knots.back(), fraction);
    if (!(s.knots.front() < u && u < s.knots.back()))
        return {};
    int k = refine(s, u);
    Spline left{s.degree,
                {s.controls.begin(), s.controls.begin() + k + 1},
                {s.weights.begin(), s.weights.begin() + k + 1},
                {s.knots.begin(), s.knots.begin() + k + s.degree + 1}};
    left.knots.push_back(u);
    Spline right{s.degree,
                 {s.controls.begin() + k, s.controls.end()},
                 {s.weights.begin() + k, s.weights.end()},
                 {s.knots.begin() + k + 1, s.knots.end()}};
    right.knots.insert(right.knots.begin(), u);
    if (!left.valid() || !right.valid())
        return {};
    return std::pair{std::move(left), std::move(right)};
}
Intersection intersect(Line l, const Ellipse &e) {
    Intersection out;
    if (!l.valid())
        return out;
    auto n = rotated(normal(l.end - l.start) * (1 / l.length()), -e.angle);
    double a = n.x * e.rx, b = n.y * e.ry, r = std::hypot(a, b);
    double h = rotated(l.start - e.center, -e.angle).dot(n);
    if (std::abs(h) > r + tolerance(e.center))
        return out;
    // Do not split one tangent into two contacts through acos roundoff.
    if (std::abs(std::abs(h) - r) <= tolerance(e.center))
        h = std::copysign(r, h);
    auto t = std::atan2(b, a), d = std::acos(std::clamp(h / r, -1., 1.));
    for (auto u : {t - d, t + d}) {
        auto point = e.at(u);
        if (positiveAngle(u - e.startAngle) <= e.sweep ||
            (point - e.at(e.startAngle)).norm() <= tolerance(point) ||
            (point - e.at(e.startAngle + e.sweep)).norm() <= tolerance(point))
            offer(out, l, point);
    }
    return out;
}
Intersection intersect(Line l, const Spline &curve) {
    Intersection out;
    if (!l.valid())
        return out;
    Spline s = curve;
    int p = s.degree;
    for (int i = p + 1; i < int(s.controls.size()); i += p)
        refine(s, s.knots[i]);
    Point axis = (l.end - l.start) * (1 / l.length());
    for (int start = 0; start < int(s.controls.size()) - 1; start += p) {
        Coeff c{}, x{}, w{};
        bool collinear = true;
        for (int j = 0; j <= p; ++j) {
            auto pt = s.controls[start + j], v = pt - l.start;
            w[j] = s.weights[start + j];
            c[j] = cross(axis, v) * w[j];
            x[j] = axis.dot(v) * w[j];
            if (std::abs(c[j]) > tolerance(pt) * w[j])
                collinear = false;
        }
        auto at = [&](double t) {
            return l.start +
                   (axis * value(x, p, t) + normal(axis) * value(c, p, t)) * (1 / value(w, p, t));
        };
        if (collinear) {
            // Partition at the finite endpoints before testing for overlap.
            std::vector<double> cuts{0, 1};
            for (double bound : {0., l.length()}) {
                Coeff f = x;
                for (int j = 0; j <= p; ++j)
                    f[j] -= bound * w[j];
                for (double t : roots(f, p))
                    cuts.push_back(t);
            }
            std::sort(cuts.begin(), cuts.end());
            for (size_t i = 1; i < cuts.size(); ++i) {
                auto a = at(cuts[i - 1]), b = at(cuts[i]);
                auto mid = at((cuts[i - 1] + cuts[i]) / 2);
                if (l.distance(mid) <= tolerance(mid) &&
                    std::max((a - b).norm(), (a - mid).norm()) > tolerance(mid))
                    out.overlap = true;
            }
            if (!out.overlap)
                for (double t : cuts)
                    offer(out, l, at(t));
        } else {
            for (double t : roots(c, p))
                offer(out, l, at(t));
            offer(out, l, s.controls[start]);
            offer(out, l, s.controls[start + p]);
        }
    }
    return out;
}
} // namespace cad
