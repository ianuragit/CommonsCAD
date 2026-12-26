#pragma once
#include "commands/geometry.h"
#include "document/association.h"
#include "geometry/contours.h"
#include <set>

namespace cad {
// Analyze an explicit working set. Contact determines components, while
// near misses are reported separately and never change the source drawing.
inline Obj topology(const Document &model, Arr ids, double gapMm) {
    std::set<int> selection;
    for (auto id : ids)
        require(selection.insert(entityNumber(id)).second, "ids");
    require(!selection.empty(), "ids", "MISSING_ARGUMENT");
    auto lookup = [&](int id) { return byId(model.entities(), id); };
    struct Path {
        QString id;
        std::vector<Shape> sides;
        std::vector<Point> ends;
        size_t component;
        bool ambiguous = false;
    };
    std::vector<Path> paths;
    size_t edgeCount = 0;
    double eps = 1e-8;
    Arr invalid, contacts, overlaps, duplicates, nested;
    for (auto id : selection) {
        auto entity = lookup(id);
        require(entity, identifier(id));
        auto &shape = entity->shape;
        require(!std::holds_alternative<Block>(shape) &&
                    !std::holds_alternative<Construction>(shape),
                identifier(id), "UNSUPPORTED_ENTITY");
        Path path{identifier(id), edges(shape), {}, paths.size()};
        require(!path.sides.empty(), path.id, "UNSUPPORTED_ENTITY");
        edgeCount += path.sides.size();
        require(edgeCount <= 256, "ids", "RESOURCE_LIMIT");
        auto box = bounds(shape);
        eps = std::max({eps, tolerance(box.low), tolerance(box.high)});
        if (auto line = std::get_if<Line>(&shape))
            path.ends = {line->start, line->end};
        if (auto arc = std::get_if<Arc>(&shape))
            path.ends = {arc->start(), arc->end()};
        if (auto poly = std::get_if<Polyline>(&shape)) {
            if (!poly->closed)
                path.ends = {poly->vertices.front(), poly->vertices.back()};
            if (!simplePath(*poly)) {
                invalid.append(path.id);
                path.ambiguous = true;
            }
        }
        paths.push_back(std::move(path));
    }
    auto close = [&](Point a, Point b) {
        return (a - b).norm() <= std::max(tolerance(a), tolerance(b));
    };
    auto endpoint = [&](const Path &p, Point point) {
        return std::any_of(p.ends.begin(), p.ends.end(), [&](Point v) { return close(v, point); });
    };
    for (size_t i = 0; i < paths.size(); ++i) {
        auto &a = paths[i];
        for (size_t j = 0; j < i; ++j) {
            auto &b = paths[j];
            Arr pair{b.id, a.id};
            auto hit = intersections(a.sides, b.sides);
            bool connected = hit.overlap || !hit.points.empty();
            for (auto point : a.ends)
                connected |= endpoint(b, point);
            if (!connected) {
                if (a.ends.empty() && b.ends.empty()) {
                    auto first = lookup(entityNumber(b.id)), second = lookup(entityNumber(a.id));
                    double area = 0;
                    if (region(first->shape, {second->id}, lookup, area))
                        nested.append(pair);
                    else if (region(second->shape, {first->id}, lookup, area))
                        nested.append(Arr{a.id, b.id});
                }
                continue;
            }
            auto from = a.component, to = b.component;
            for (auto &path : paths)
                if (path.component == from)
                    path.component = to;
            if (hit.overlap) {
                overlaps.append(pair);
                auto &u = lookup(entityNumber(a.id))->shape;
                auto &v = lookup(entityNumber(b.id))->shape;
                bool same = kind(u) == kind(v) && parameters(u) == parameters(v);
                if (std::holds_alternative<Line>(u) && std::holds_alternative<Line>(v))
                    same |= close(a.ends.front(), b.ends.back()) &&
                            close(a.ends.back(), b.ends.front());
                if (same)
                    duplicates.append(pair);
                a.ambiguous = b.ambiguous = true;
            }
            for (auto point : hit.points)
                if (!endpoint(a, point) || !endpoint(b, point)) {
                    contacts.append(Obj{{"ids", pair}, {"point", xy(point)}});
                    a.ambiguous = b.ambiguous = true;
                    require(contacts.size() <= 128, "ids", "RESPONSE_TOO_LARGE");
                }
        }
    }
    struct Tip {
        size_t path;
        Point point;
    };
    std::vector<Tip> tips;
    Arr ends, branches, gaps, components;
    for (size_t i = 0; i < paths.size(); i++) {
        auto &p = paths[i];
        for (auto v : p.ends) {
            int degree = 0;
            for (auto &other : paths)
                for (auto q : other.ends)
                    degree += close(v, q);
            if (degree == 1) {
                tips.push_back({i, v});
                ends.append(Obj{{"id", p.id}, {"point", xy(v)}});
            } else if (degree > 2) {
                branches.append(Obj{{"id", p.id}, {"point", xy(v)}, {"degree", degree}});
                p.ambiguous = true;
            }
        }
    }
    for (size_t i = 0; i < tips.size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            auto distance = (tips[i].point - tips[j].point).norm();
            if (distance <= gapMm)
                gaps.append(Obj{{"endpoints", Arr{int(j), int(i)}}, {"distanceMm", distance}});
            require(gaps.size() <= 128, "gapMm", "RESPONSE_TOO_LARGE");
        }
    for (size_t i = 0; i < paths.size(); ++i) {
        Arr members;
        bool ambiguous = false, open = false;
        for (auto &p : paths)
            if (p.component == i) {
                members.append(p.id);
                ambiguous |= p.ambiguous;
            }
        if (members.empty())
            continue;
        for (auto tip : tips)
            open |= paths[tip.path].component == i;
        components.append(Obj{{"ids", members},
                              {"status", ambiguous ? "ambiguous"
                                         : open    ? "open"
                                                   : "closed"}});
    }
    return {{"components", components},
            {"endpoints", ends},
            {"branches", branches},
            {"gaps", gaps},
            {"gapMm", gapMm},
            {"maxEndpointToleranceMm", eps},
            {"selfIntersections", invalid},
            {"overlaps", overlaps},
            {"duplicates", duplicates},
            {"interiorContacts", contacts},
            {"contains", nested}};
}
} // namespace cad
