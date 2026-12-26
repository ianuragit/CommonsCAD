#pragma once
#include "intersections.h"

namespace cad {
// Normalized parameter, independent of the original knot interval.
std::optional<std::pair<Spline, Spline>> splitSpline(Spline curve, double fraction);
Intersection intersect(Line line, const Ellipse &ellipse);
Intersection intersect(Line line, const Spline &curve);
} // namespace cad
