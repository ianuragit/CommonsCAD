#pragma once
#include "network.h"
namespace cad::sketch {
struct LoopPoint {
    Point position;
    bool pinned;
};
struct LoopResult {
    Status status;
    int entity;
};
// Each point has one incoming offset. The j-th entry is measured from
// the following entry, wrapping back to the first.
LoopResult solveLoop(std::vector<LoopPoint> &points, const std::vector<Drivers> &dimensions);
} // namespace cad::sketch
