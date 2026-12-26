#include "commands/blocks.h"
#include "commands/clipboard.h"
#include "commands/drafting.h"
#include "document/association.h"
#include "geometry/contours.h"
#include "inspection.h"
#include "service.h"
#include "topology.h"
#include <QCryptographicHash>
namespace cad {
static Arr boxArray(Box b) { return {xy(b.low), xy(b.high)}; }
Obj DocumentService::query(Obj q) const {
    auto name = q["query"].toString();
    int rev = drawing.revision();
    require(!q.contains("cursor") || name == "entities" || name == "measure" ||
                name == "constraints",
            "cursor", "RESYNC_REQUIRED");
    require(!q.contains("baseRev") || q["baseRev"] == rev, "baseRev", "STALE_REVISION");
    Obj result;
    int budget = q["bytes"].toInt(8192);
    if (name == "component") {
        auto ids = q["ids"].toArray();
        require(ids.size() == 1, "ids");
        result = inspectComponent(drawing, entityNumber(ids.first()));
    } else if (name == "receipt") {
        auto previous = q["session"].toString(), request = q["requestId"].toString();
        require(!QUuid(previous).isNull() && !request.isEmpty(), "session");
        result =
            outcomes.value(previous + "/" + handle + "/" + request, Obj{{"status", "unknown"}});
    } else if (name == "features" || name == "entity") {
        auto ids = q["ids"].toArray();
        require(ids.size() == 1, "ids");
        auto entity = byId(drawing.entities(), entityNumber(ids[0]));
        require(entity, "ids");
        result = inspectFeatures(drawing, *entity);
    } else if (name == "validate")
        result = inspectDrawing(drawing, q);
    else if (name == "topology")
        result = topology(drawing, q["ids"].toArray(), q.value("gapMm").toDouble(.1));
    else if (name == "fragment")
        result = copyFragment(drawing, q["ids"].toArray());
    else if (name == "blocks") {
        auto &table = drawing.drafting().blocks;
        if (q.contains("block")) {
            auto key = q["block"].toString().toStdString();
            require(table.contains(key), "block", "BLOCK_REFERENCE");
            result = blockData({{key, table.at(key)}});
        } else {
            Arr names;
            for (auto &[key, _] : table)
                names.append(QString::fromStdString(key));
            result["names"] = names;
        }
    } else if (name == "drafting")
        result = settings(drawing.drafting());
    else if (name == "region") {
        auto ids = q["ids"].toArray();
        require(!ids.empty() && ids.size() <= 65, "ids");
        auto lookup = [&](int id) { return byId(drawing.entities(), id); };
        auto outer = lookup(entityNumber(ids.at(0)));
        require(outer, "ids");
        std::vector<int> holes;
        Arr refs;
        for (int i = 1; i < ids.size(); ++i) {
            holes.push_back(entityNumber(ids.at(i)));
            refs.append(ids.at(i));
        }
        double area = 0;
        require(region(outer->shape, holes, lookup, area), "ids", "INVALID_REGION");
        double perimeter = std::visit([](auto &v) { return v.length(); }, outer->shape);
        for (auto id : holes)
            perimeter += std::visit([](const auto &v) { return v.length(); }, lookup(id)->shape);
        result = {{"outer", ids.at(0)},
                  {"holes", refs},
                  {"areaMm2", area},
                  {"boundaryMm", perimeter},
                  {"method", "analytic"}};
    } else if (name == "fillets") {
        auto ids = q["ids"].toArray();
        require(ids.size() == 2 && ids[0] != ids[1], "ids");
        require(q.contains("radius"), "radius", "MISSING_ARGUMENT");
        auto a = byId(drawing.entities(), entityNumber(ids[0])),
             b = byId(drawing.entities(), entityNumber(ids[1]));
        require(a && b, "ids");
        Arr arcs;
        for (auto &arc : tangentBlends(a->shape, b->shape, q["radius"].toDouble()))
            arcs.append(parameters(arc));
        result = {{"solutions", arcs}, {"units", "mm"}};
    } else if (name == "intersections") {
        auto ids = q["ids"].toArray();
        require(ids.size() == 2 && ids.at(0) != ids.at(1), "ids");
        auto segments = [&](Value id) {
            auto e = byId(drawing.entities(), entityNumber(id));
            require(e, "ids");
            if (auto block = std::get_if<Block>(&e->shape)) {
                size_t count = 0;
                for (auto &part : block->resolved->parts) {
                    if (auto poly = std::get_if<Polyline>(&part))
                        count += poly->count();
                    else
                        count += std::holds_alternative<Rectangle>(part) ? 4 : 1;
                }
                require(count <= 4096, "parts", "RESOURCE_LIMIT");
            }
            auto result = intersectionEdges(e->shape);
            require(!result.empty(), "ids", "UNSUPPORTED_ENTITY");
            return result;
        };
        auto first = segments(ids[0]), second = segments(ids[1]);
        require(first.size() * second.size() <= 262144, "intersections", "RESOURCE_LIMIT");
        size_t work = 0;
        for (const auto &a : first)
            for (const auto &b : second) {
                if (parametric(a) || parametric(b)) {
                    require(std::holds_alternative<Line>(a) || std::holds_alternative<Line>(b),
                            "ids", "UNSUPPORTED_ENTITY");
                    const auto &curve = parametric(a) ? a : b;
                    auto spline = std::get_if<Spline>(&curve);
                    work += spline ? spline->controls.size() : 1;
                    require(work <= 16384, "intersections", "RESOURCE_LIMIT");
                }
            }
        auto hit = intersections(first, second);
        require(hit.points.size() <= 512, "ids", "RESPONSE_TOO_LARGE");
        Arr points;
        for (auto p : hit.points)
            points.append(xy(p));
        result = {{"kind", hit.overlap      ? "overlap"
                           : points.empty() ? "none"
                                            : "discrete"},
                  {"points", points},
                  {"units", "mm"}};
    } else if (name == "ui_state" || name == "selection") {
        require(!uiState.empty(), "ui", "UI_BUSY");
        result = name == "ui_state" ? uiState
                                    : Obj{{"selection", uiState["selection"]},
                                          {"count", uiState["selectionCount"]},
                                          {"ids", uiState.value("ids")}};
    } else if (name == "layers")
        result["layers"] = layerData(drawing.layers());
    else if (name == "summary") {
        Obj counts, byLayer;
        int constrained = 0, orphans = 0;
        auto &network = drawing.drafting().network;
        std::optional<Box> box;
        for (auto &e : drawing.entities()) {
            auto key = kind(e.shape);
            counts[key] = counts[key].toInt() + 1;
            auto layer = QString::fromStdString(e.layer);
            byLayer[layer] = byLayer.value(layer).toInt() + 1;
            if (!e.drivers.empty() || network.links.contains(e.id))
                ++constrained;
            if (auto mark = std::get_if<Annotation>(&e.shape); mark && mark->orphan)
                ++orphans;
            if (std::holds_alternative<Construction>(e.shape))
                continue;
            auto b = bounds(e.shape);
            if (!box)
                box = b;
            box->include(b.low);
            box->include(b.high);
        }
        result = {
            {"units", "mm"}, {"counts", counts}, {"dirty", drawing.dirty()}, {"space", "model"}};
        result["byLayer"] = byLayer;
        result["constrained"] = constrained;
        result["orphaned"] = orphans;
        result["frame"] = QString::fromStdString(drawing.drafting().active);
        if (box)
            result["bounds"] = boxArray(*box);
    } else if (name == "history") {
        for (bool redo : {false, true})
            if (auto edit = drawing.top(redo)) {
                result[redo ? "redo" : "undo"] = "u" + QString::number(edit->id);
                result[redo ? "redoOrigin" : "undoOrigin"] =
                    edit->origin == "Desktop" ? "Desktop" : "Automation";
            }
    } else if (name == "changes") {
        require(q.contains("since"), "since", "MISSING_ARGUMENT");
        int since = q["since"].toInt();
        require(since <= rev && since >= std::max(0, rev - 256), "since", "RESYNC_REQUIRED");
        Arr changes;
        for (auto &delta : drawing.journal())
            if (delta.revision > since) {
                Arr ids;
                for (auto id : delta.ids)
                    ids.append(identifier(id));
                Obj entry{{"rev", delta.revision}};
                if (!ids.empty())
                    entry[delta.removed ? "deleted" : "created"] = ids;
                if (!delta.erased.empty()) {
                    Arr erased;
                    for (auto id : delta.erased)
                        erased.append(identifier(id));
                    entry[delta.removed ? "created" : "deleted"] = erased;
                }
                Arr modified;
                for (auto id : delta.modified)
                    modified.append(identifier(id));
                if (!modified.empty())
                    entry["modified"] = modified;
                if (delta.drafting)
                    entry["draftingChanged"] = true;
                if (delta.layers)
                    entry["layersChanged"] = true;
                changes.append(entry);
            }
        result["changes"] = changes;
    } else {
        Arr selection;
        if (q.value("selected").toBool()) {
            require(uiState["ids"].isArray() && uiState["rev"] == rev && uiState["doc"] == handle,
                    "selection", "UI_BUSY");
            selection = uiState["ids"].toArray();
            q["selectionIds"] = selection;
        }
        int offset = 0;
        auto cursorPrefix = [this, rev, q]() {
            auto filters = q;
            for (auto key : {"cursor", "bytes", "limit", "fields", "baseRev"})
                filters.remove(key);
            auto digest = QCryptographicHash::hash(persistent.toUtf8() + compact(filters),
                                                   QCryptographicHash::Sha256);
            return QString::number(rev) + ":" + QString::fromLatin1(digest.left(10).toHex()) + ":";
        };
        if (q.contains("cursor")) {
            auto parts = q["cursor"].toString().split(':');
            bool ok = false;
            offset = parts.last().toInt(&ok);
            require(ok && offset > 0 && q["cursor"] == cursorPrefix() + QString::number(offset),
                    "cursor", "RESYNC_REQUIRED");
        }
        auto ids = q["ids"].toArray(), fields = q["fields"].toArray(),
             window = q["bounds"].toArray();
        std::optional<Box> region;
        if (!window.empty()) {
            region = Box{point(window.at(0)), point(window.at(1))};
            require(region->low.x <= region->high.x && region->low.y <= region->high.y, "bounds");
        }
        Arr items;
        int total = 0, used = 96;
        bool full = false;
        std::vector<size_t> candidates;
        require(!q.contains("window") || region.has_value(), "bounds", "MISSING_ARGUMENT");
        if (region)
            candidates = drawing.within(*region);
        auto &entities = drawing.entities();
        const std::vector<int> *members = nullptr;
        if (q.contains("group")) {
            auto &table = drawing.drafting().groups;
            auto name = q["group"].toString().toStdString();
            require(table.contains(name), "group");
            members = &table.at(name);
        }
        for (size_t i = 0; i < (region ? candidates.size() : entities.size()); ++i) {
            const auto &e = entities[region ? candidates[i] : i];
            if (members && !std::binary_search(members->begin(), members->end(), e.id))
                continue;
            if (q.contains("layer") && q["layer"] != QString::fromStdString(e.layer))
                continue;
            if (q.contains("visible") && q["visible"] != drawing.visible(e))
                continue;
            auto &style = drawing.layers().at(e.layer);
            if (q.contains("pattern") && q["pattern"] != QString::fromStdString(style.pattern))
                continue;
            if (q.contains("color") &&
                q["color"].toString().compare(QString::fromStdString(style.color),
                                              Qt::CaseInsensitive) != 0)
                continue;
            if (region && q.contains("window") &&
                !windowHit(e.shape, *region, q["window"] == "cross"))
                continue;
            if (q.value("selected").toBool() && !selection.contains(identifier(e.id)))
                continue;
            if (!ids.empty() && !ids.contains(identifier(e.id)))
                continue;
            if (q.contains("type") && q["type"] != kind(e.shape))
                continue;
            if (region && !bounds(e.shape).overlaps(*region))
                continue;
            auto guide = std::get_if<Construction>(&e.shape);
            if (region && guide && !guide->clip(*region))
                continue;
            if (total++ < offset || full)
                continue;
            Obj item = describe(e);
            if (name == "constraints") {
                auto freedom = sketch::remaining(e.shape, e.drivers);
                item = {{"id", identifier(e.id)},
                        {"constraints", item.value("constraints").toObject()},
                        {"status", freedom < 0 ? "unsupported"
                                   : freedom   ? "under"
                                               : "fully"}};
                if (freedom >= 0)
                    item["degreesOfFreedom"] = freedom;
                auto &net = drawing.drafting().network;
                if (net.links.contains(e.id)) {
                    auto &link = net.links.at(e.id);
                    item["link"] = linkData(link);
                    item.remove("degreesOfFreedom");
                    item["status"] = "linked";
                }
                Obj formulas;
                for (auto &[key, expr] : net.bindings)
                    if (key.first == e.id)
                        formulas[QString::fromStdString(key.second)] = QString::fromStdString(expr);
                if (!formulas.empty())
                    item["expressions"] = formulas;
            } else if (name == "measure") {
                item = {{"id", identifier(e.id)},
                        {"lengthMm", std::visit([](auto s) { return s.length(); }, e.shape)},
                        {"method", "analytic"}};
                if (guide)
                    item = {{"id", identifier(e.id)}, {"unbounded", true}};
                if (auto a = std::get_if<Annotation>(&e.shape)) {
                    item = {{"id", identifier(e.id)}, {"orphan", a->orphan}};
                    if (!a->orphan && a->source && a->type != "centerMark")
                        item[a->angular()         ? "valueRad"
                             : a->type == "hatch" ? "areaMm2"
                                                  : "valueMm"] = a->value;
                    if (!a->overrideText.empty())
                        item["overridden"] = true;
                }
                if (auto l = std::get_if<Line>(&e.shape)) {
                    auto v = l->end - l->start;
                    item["delta"] = xy(v);
                    item["angle"] = std::atan2(v.y, v.x);
                }
                if (auto p = std::get_if<Polyline>(&e.shape); p && p->closed) {
                    if (auto c = centroid(*p))
                        item["centroid"] = xy(*c);
                }
                if (auto c = std::get_if<Circle>(&e.shape)) {
                    item["centroid"] = xy(c->center);
                    item["radius"] = c->radius;
                    item["diameter"] = 2 * c->radius;
                }
                if (auto r = std::get_if<Rectangle>(&e.shape))
                    item["centroid"] = xy((r->low + r->high) * .5);
                if (std::holds_alternative<Spline>(e.shape)) {
                    item["method"] = "64 chords per knot span";
                    item["approximate"] = true;
                }
                if (auto poly = std::get_if<Polyline>(&e.shape); poly && poly->closed)
                    item["signedAreaMm2"] = poly->signedArea();
                if (auto ellipse = std::get_if<Ellipse>(&e.shape)) {
                    item["method"] = "Simpson 512";
                    item["approximate"] = true;
                    if (ellipse->complete())
                        item["areaMm2"] = std::numbers::pi * ellipse->rx * ellipse->ry;
                }
                if (auto r = std::get_if<Rectangle>(&e.shape))
                    item["areaMm2"] = r->area();
                if (auto c = std::get_if<Circle>(&e.shape))
                    item["areaMm2"] = c->area();
            } else if (!fields.empty()) {
                if (fields.contains("parts"))
                    if (auto b = std::get_if<Block>(&e.shape)) {
                        Arr parts;
                        for (auto &shape : b->resolved->parts) {
                            auto part = parameters(shape);
                            part["type"] = kind(shape);
                            parts.append(part);
                        }
                        item["parts"] = parts;
                    }
                if (fields.contains("features")) {
                    Arr points;
                    for (auto p : features(e.shape))
                        points.append(xy(p));
                    item["features"] = points;
                }
                if (!guide)
                    item["bounds"] = boxArray(bounds(e.shape));
                if (auto l = std::get_if<Line>(&e.shape))
                    item["midpoint"] = xy((l->start + l->end) * 0.5);
                for (auto key : item.keys())
                    if (!fields.contains(key))
                        item.remove(key);
            }
            int bytes = compact(item).size() + 1;
            if (items.size() >= q["limit"].toInt(100) || used + bytes > budget) {
                full = true;
                continue;
            }
            used += bytes;
            items.append(item);
        }
        require(!items.empty() || !full, "fields", "RESPONSE_TOO_LARGE");
        result = {{"items", items}, {"total", total}};
        if (full)
            result["cursor"] = cursorPrefix() + QString::number(offset + items.size());
    }
    require(compact(result).size() <= budget, "bytes", "RESPONSE_TOO_LARGE");
    return result;
}
} // namespace cad
