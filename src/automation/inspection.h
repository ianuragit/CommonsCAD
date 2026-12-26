#pragma once
#include "commands/geometry.h"
#include "document/association.h"
#include "io/dxf.h"
#include "topology.h"
namespace cad {
// Feature keys are local to the entity and revision. The index refers to
// the original vertex or segment even when a circular span runs clockwise.
inline Obj inspectFeatures(const Document &model, const Entity &entity) {
    auto &shape = entity.shape;
    Obj points;
    auto add = [&](QString key, Point p) { points[key] = xy(p); };
    auto indexed = [](QString kind, size_t i) { return kind + "." + QString::number(i); };
    if (auto line = std::get_if<Line>(&shape)) {
        add("start", line->start);
        add("end", line->end);
        add("midpoint", (line->start + line->end) * .5);
    } else if (auto arc = std::get_if<Arc>(&shape)) {
        add("start", arc->start());
        add("end", arc->end());
        add("center", arc->center);
        add("midpoint", arc->at(arc->startAngle + arc->sweep / 2));
        for (int i = 0; i < 4; ++i)
            if (arc->contains(i * fullTurn / 4))
                add(indexed("quadrant", i), arc->at(i * fullTurn / 4));
    } else if (auto path = std::get_if<Polyline>(&shape)) {
        for (size_t i = 0; i < path->vertices.size(); ++i)
            add(indexed("vertex", i), path->vertices[i]);
        for (size_t i = 0; i < path->count(); ++i) {
            auto [a, b] = path->chord(i);
            if (path->bulge(i)) {
                auto arc = path->curve(i);
                add(indexed("center", i), arc.center);
                add(indexed("midpoint", i), arc.at(arc.startAngle + arc.sweep / 2));
            } else
                add(indexed("midpoint", i), (a + b) * .5);
        }
    } else if (auto ellipse = std::get_if<Ellipse>(&shape)) {
        add("center", ellipse->center);
        if (!ellipse->complete()) {
            add("start", ellipse->at(ellipse->startAngle));
            add("end", ellipse->at(ellipse->startAngle + ellipse->sweep));
        }
        for (int i = 0; i < 4; ++i)
            if (positiveAngle(i * fullTurn / 4 - ellipse->startAngle) <= ellipse->sweep)
                add(indexed("quadrant", i), ellipse->at(i * fullTurn / 4));
    } else {
        auto p = features(shape);
        if (std::holds_alternative<Circle>(shape)) {
            add("center", p[0]);
            for (int i = 0; i < 4; ++i)
                add(indexed("quadrant", i), p[i + 1]);
        } else if (std::holds_alternative<Rectangle>(shape)) {
            for (int i = 0; i < 4; ++i) {
                add(indexed("vertex", i), p[i]);
                add(indexed("midpoint", i), p[i + 4]);
            }
            add("center", p[8]);
        } else if (std::holds_alternative<Spline>(shape)) {
            add("start", p[0]);
            add("parameterHalf", p[1]);
            add("end", p[2]);
        } else if (std::holds_alternative<Construction>(shape)) {
            add("start", p[0]);
            add("directionPoint", p[1]);
        } else
            add(std::holds_alternative<Node>(shape) ? "node" : "insertion", p[0]);
    }
    auto key = QString::fromStdString(entity.layer);
    Obj out{
        {"entity", describe(entity)},
        {"points", points},
        {"units", "mm"},
        {"layerStyle", layerData({{entity.layer, model.layers().at(entity.layer)}}).value(key)}};
    if (!std::holds_alternative<Construction>(shape)) {
        auto box = bounds(shape);
        out["bounds"] = Arr{xy(box.low), xy(box.high)};
    }
    return out;
}
inline Obj inspectDrawing(const Document &model, const Obj &q) {
    int broken = 0, driven = 0;
    Arr examples;
    for (auto &e : model.entities()) {
        if (auto mark = std::get_if<Annotation>(&e.shape); mark && mark->orphan) {
            ++broken;
            if (examples.size() < 10)
                examples.append(identifier(e.id));
        }
        if (!e.drivers.empty() || model.drafting().network.links.contains(e.id))
            ++driven;
    }
    Obj out{{"orphaned", broken}, {"orphanExamples", examples}, {"constrained", driven}};
    if (q.contains("ids"))
        out["topology"] = topology(model, q["ids"].toArray(), q.value("gapMm").toDouble(.1));
    // Call the real writer in memory. This checks the exact selected version
    // without granting a file path or maintaining a second export rule set.
    if (q.contains("version")) {
        int version = q["version"].toString().toInt();
        Obj losses, dxf{{"version", version}};
        try {
            dxf["bytes"] = writeDxf(model, version, &losses).size();
            dxf["ok"] = true;
        } catch (Failure f) {
            dxf["ok"] = false;
            dxf["firstError"] = error(f).value("error");
        }
        if (!losses.empty())
            dxf["losses"] = losses;
        out["dxf"] = dxf;
    }
    return out;
}
// Only committed, validated graphs are inspected. The link graph is a
// directed forest after contracting any point loops validated for full row rank. In source
// order its Jacobian is block triangular. Each accepted relation constrains
// independent target coordinates after the local driver rank checks, so its
// target rank adds to the total. Unilateral contact limits are not equations.
inline Obj inspectComponent(const Document &model, int seed) {
    auto &links = model.drafting().network.links;
    std::map<int, std::vector<int>> neighbors;
    for (auto &[id, link] : links) {
        neighbors[id].push_back(link.source);
        neighbors[link.source].push_back(id);
    }
    std::set<int> found;
    std::vector<int> pending{seed};
    int variables = 0, drivers = 0, relations = 0, root = 0;
    while (!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        if (!found.insert(id).second)
            continue;
        auto e = byId(model.entities(), id);
        require(e, "ids");
        int count = sketch::freedom(e->shape);
        require(count >= 0, identifier(id), "UNSUPPORTED_ENTITY");
        variables += count;
        drivers += count - sketch::remaining(e->shape, e->drivers);
        if (links.contains(id)) {
            auto &link = links.at(id);
            if (link.kind == "offset")
                relations += int(link.dimensions.size());
            else if (link.kind == "coincident" || link.kind == "midpoint" ||
                     link.kind == "concentric")
                relations += 2;
            else
                relations += 1;
        } else
            root = id;
        auto &next = neighbors[id];
        pending.insert(pending.end(), next.begin(), next.end());
    }
    // A loop has no source node. Report a stable representative and distinguish it from a root.
    bool loop = !root;
    if (loop) {
        int id = seed;
        for (size_t n = 0; n < found.size(); ++n)
            id = links.at(id).source;
        root = id;
        for (int i = links.at(id).source; i != id; i = links.at(i).source)
            root = std::min(root, i);
    }
    int remaining = variables - drivers - relations;
    require(remaining >= 0, "component", "CONSTRAINT_CONFLICT");
    Arr members;
    for (int id : found)
        members.append(identifier(id));
    Obj result{{"root", identifier(root)},
               {"ids", members},
               {"variables", variables},
               {"driverRank", drivers},
               {"relationRank", relations},
               {"degreesOfFreedom", remaining},
               {"status", remaining ? "under" : "fully"}};
    if (loop)
        result["cyclic"] = true;
    return result;
}
} // namespace cad
