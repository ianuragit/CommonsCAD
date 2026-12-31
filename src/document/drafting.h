#pragma once
#include "constraints/network.h"
#include "geometry/geometry.h"
#include <map>
namespace cad {
struct Frame {
    Point origin{};
    double angle = 0;
    Point vector(Point v) const { return rotated(v, angle); }
    Point world(Point p) const { return origin + vector(p); }
    Point local(Point p) const { return rotated(p - origin, -angle); }
    bool operator==(const Frame &b) const {
        return origin.x == b.origin.x && origin.y == b.origin.y && angle == b.angle;
    }
};
struct Definition {
    Point base;
    std::vector<Shape> members;
    std::map<std::string, Annotation> attributes;
};
using Blocks = std::map<std::string, std::shared_ptr<const Definition>>;
struct Viewport {
    Point corner, size, center;
    double scale;
    bool locked;
    std::vector<std::string> hidden;
};
struct Sheet {
    Point paper;
    double margin;
    std::string title;
    bool border, mono;
    std::vector<Viewport> views;
};
struct Drafting {
    std::map<std::string, std::shared_ptr<const Annotation>> presets;
    std::map<std::string, std::vector<int>> groups;
    std::map<std::string, std::array<double, 3>> cameras;
    sketch::Network network;
    std::map<std::string, std::shared_ptr<const Sheet>> sheets;
    Blocks blocks;
    std::vector<std::string> order{"0"};
    std::string isolate, active = "World";
    std::map<std::string, Frame> frames;
    Frame frame() const { return active == "World" ? Frame{} : frames.at(active); }
    bool operator==(const Drafting &) const = default;
};
} // namespace cad
