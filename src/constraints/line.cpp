#include "solver.h"
namespace cad::sketch {
// Solve in displacement coordinates. Use the nearest branch of the circle/axis
// intersection so resizing a mirrored part preserves the side of its free axis.
Status solveLine(Line &line, const Drivers &values, bool apply) {
    const Point old = line.end - line.start;
    const double tol = tolerance(line.start);
    std::optional<double> x, y, length, angle;
    int equations = 0;
    bool horizontal = false, vertical = false;
    for (const auto &[key, v] : values) {
        if (!std::isfinite(v))
            return Status::conflict;
        if (key == "anchor" || key == "fixed") {
            if (v != 1)
                return Status::conflict;
            continue;
        }
        ++equations;
        if (key == "distanceX")
            x = v;
        else if (key == "distanceY")
            y = v;
        else if (key == "angle") {
            if (std::abs(v) > fullTurn)
                return Status::conflict;
            angle = v;
        } else if (key == "length") {
            if (v <= tol)
                return Status::conflict;
            length = v;
        } else if (key == "horizontal" || key == "vertical") {
            if (v != 1)
                return Status::conflict;
            (key == "horizontal" ? horizontal : vertical) = true;
        } else
            return Status::unsupported;
    }
    if (horizontal && vertical)
        return Status::conflict;
    if (horizontal) {
        if (y && std::abs(*y) > tol)
            return Status::conflict;
        y = 0;
    }
    if (vertical) {
        if (x && std::abs(*x) > tol)
            return Status::conflict;
        x = 0;
    }
    Point delta = old;
    Point axis{};
    if (angle)
        axis = {std::cos(*angle), std::sin(*angle)};
    if (apply) {
        if (angle) {
            double size = length.value_or(old.norm());
            if (!length) {
                if (x && std::abs(axis.x) > 1e-12)
                    size = *x / axis.x;
                else if (y && std::abs(axis.y) > 1e-12)
                    size = *y / axis.y;
            }
            delta = axis * size;
        } else if (x && y)
            delta = {*x, *y};
        else if (x || y) {
            auto coordinate = x ? *x : *y;
            double other = x ? old.y : old.x;
            if (length || horizontal || vertical) {
                auto radius = length.value_or(old.norm());
                if (std::abs(coordinate) > radius + tol)
                    return Status::conflict;
                other = std::copysign(
                    std::sqrt(std::max(0., (radius - coordinate) * (radius + coordinate))), other);
            }
            delta = x ? Point{coordinate, other} : Point{other, coordinate};
        } else if (length)
            delta = old * (*length / old.norm());
    }
    Line candidate{line.start, apply ? line.start + delta : line.end};
    if (!candidate.valid())
        return Status::conflict;
    delta = candidate.end - line.start;
    double size = delta.norm();
    if ((x && std::abs(delta.x - *x) > tol) || (y && std::abs(delta.y - *y) > tol) ||
        (length && std::abs(size - *length) > tol) || (angle && (delta - axis * size).norm() > tol))
        return Status::conflict;
    // Count independent normalized gradients after the residual check. A tangent
    // intersection has zero first-order separation and cannot be driven stably.
    int rank = int(bool(x)) + int(bool(y));
    if (length && rank < 2 && ((!x && !y) || (x ? std::abs(delta.y) : std::abs(delta.x)) > tol))
        ++rank;
    if (angle && rank < 2 &&
        (length || (!x && !y) || (x ? std::abs(delta.x) : std::abs(delta.y)) > tol))
        ++rank;
    if (equations > rank)
        return Status::redundant;
    if (apply)
        line = candidate;
    return Status::valid;
}
} // namespace cad::sketch
