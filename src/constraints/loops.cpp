#include "loops.h"
#include <numeric>
namespace cad::sketch {
namespace {
using Vector = std::vector<double>;
struct Equation {
    Vector gradient;
    double residual, tolerance;
    int point;
};
double dot(const Vector &a, const Vector &b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.);
}
} // namespace
LoopResult solveLoop(std::vector<LoopPoint> &points, const std::vector<Drivers> &dims) {
    int n = int(points.size());
    if (n < 2 || n > 32 || dims.size() != points.size())
        return {Status::unsupported, 0};
    auto state = points;
    // Residuals have length units, including the signed distance from
    // an angular ray. Pinned coordinates never participate in a step.
    auto build = [&](const auto &values, std::vector<Equation> &rows) {
        for (int i = 0; i < n; ++i) {
            int j = (i + 1) % n;
            auto a = values[i].position, b = values[j].position, v = a - b;
            if (!a.valid() || !b.valid() || dims[i].empty())
                return i;
            double eps = std::max(tolerance(a), tolerance(b));
            for (const auto &[key, target] : dims[i]) {
                Point g{};
                double error = 0;
                if (key == "distanceX") {
                    g = {1, 0};
                    error = v.x - target;
                } else if (key == "distanceY") {
                    g = {0, 1};
                    error = v.y - target;
                } else if (key == "length") {
                    if (v.norm() <= eps || target <= eps)
                        return i;
                    g = v * (1 / v.norm());
                    error = v.norm() - target;
                } else if (key == "angle") {
                    if (std::abs(target) > fullTurn || v.norm() <= eps)
                        return i;
                    auto axis = rotated({1, 0}, target);
                    if (axis.dot(v) <= eps)
                        return i;
                    g = {-axis.y, axis.x};
                    error = g.dot(v);
                } else
                    return i;
                Vector grad(2 * n);
                if (!values[i].pinned) {
                    grad[2 * i] = g.x;
                    grad[2 * i + 1] = g.y;
                }
                if (!values[j].pinned) {
                    grad[2 * j] = -g.x;
                    grad[2 * j + 1] = -g.y;
                }
                rows.push_back({std::move(grad), error, eps, i});
            }
        }
        return -1;
    };
    auto score = [](const auto &rows) {
        double total = 0;
        for (auto &r : rows)
            total += r.residual * r.residual;
        return total;
    };
    int worst = 0;
    for (int iteration = 0; iteration <= 32; ++iteration) {
        std::vector<Equation> rows;
        if (auto bad = build(state, rows); bad >= 0)
            return {Status::conflict, bad};
        double error = 0;
        for (auto &row : rows)
            if (double ratio = std::abs(row.residual) / row.tolerance; ratio > error) {
                worst = row.point;
                error = ratio;
            }
        // Orthogonalize the Jacobian rows twice to control loss of
        // orthogonality. Each independent row adds the minimum motion in
        // a direction that preserves all preceding linearized equations.
        std::vector<Vector> basis;
        Vector step(2 * n);
        int dependent = -1;
        for (auto &row : rows) {
            auto q = row.gradient;
            for (int pass = 0; pass < 2; ++pass)
                for (auto &axis : basis) {
                    double proj = dot(axis, q);
                    for (size_t k = 0; k < q.size(); ++k)
                        q[k] -= proj * axis[k];
                }
            double norm = std::sqrt(dot(q, q));
            double rhs = -row.residual - dot(row.gradient, step);
            if (norm < 1e-10) {
                if (error > 1 && std::abs(rhs) > row.tolerance)
                    return {Status::conflict, row.point};
                dependent = row.point;
                continue;
            }
            for (size_t k = 0; k < q.size(); ++k) {
                q[k] /= norm;
                step[k] += q[k] * (rhs / norm);
            }
            basis.push_back(std::move(q));
        }
        if (error <= 1) {
            if (dependent >= 0)
                return {Status::redundant, dependent};
            points = std::move(state);
            return {Status::valid, 0};
        }
        bool accepted = false;
        for (double t = 1; t >= 1. / 1024; t *= .5) {
            auto trial = state;
            for (int i = 0; i < n; i++)
                trial[i].position = trial[i].position + Point{step[2 * i], step[2 * i + 1]} * t;
            std::vector<Equation> next;
            if (build(trial, next) < 0 && score(next) < score(rows)) {
                state = std::move(trial);
                accepted = true;
                break;
            }
        }
        if (!accepted)
            break;
    }
    return {Status::conflict, worst};
}
} // namespace cad::sketch
