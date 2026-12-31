#include "clipboard.h"
#include "blocks.h"
#include "constraints.h"
#include "document/association.h"
#include <set>
namespace cad {
Obj copyFragment(const Document &model, const Arr &ids) {
    require(!ids.empty() && ids.size() <= 128, "ids", "RESOURCE_LIMIT");
    std::set<int> keys;
    for (auto token : ids) {
        int key = entityNumber(token);
        require(byId(model.entities(), key), "ids");
        keys.insert(key);
    }
    Layers layers{{"0", model.layers().at("0")}};
    Blocks needed;
    std::function<void(const Shape &)> include = [&](const Shape &shape) {
        if (auto b = std::get_if<Block>(&shape); b && !needed.contains(b->name)) {
            needed[b->name] = model.drafting().blocks.at(b->name);
            for (auto &s : needed[b->name]->members)
                include(s);
        }
    };
    Arr items;
    for (auto key : keys) {
        auto &net = model.drafting().network;
        require(!net.links.contains(key) &&
                    std::none_of(net.bindings.begin(), net.bindings.end(),
                                 [&](auto &row) { return row.first.first == key; }),
                "network", "CONSTRAINT_CONFLICT");
        auto &e = *byId(model.entities(), key);
        if (auto a = std::get_if<Annotation>(&e.shape); a && a->source) {
            require(!a->orphan && keys.contains(a->source), "source", "INCOMPLETE_SELECTION");
            require(!a->reference || keys.contains(a->reference), "other", "INCOMPLETE_SELECTION");
            for (auto id : a->boundary)
                require(keys.contains(id), "boundary", "INCOMPLETE_SELECTION");
            for (auto hole : a->holes)
                require(keys.contains(hole), "holes", "INCOMPLETE_SELECTION");
        }
        include(e.shape);
        layers[e.layer] = model.layers().at(e.layer);
        items.append(describe(e));
    }
    return {{"geometry", items}, {"layers", layerData(layers)}, {"blocks", blockData(needed)}};
}
static std::string availableName(const auto &table, std::string key) {
    if (!table.contains(key))
        return key;
    auto base = QString::fromStdString(key).left(40).trimmed().toStdString();
    for (int i = 1; i <= 256; ++i) {
        auto candidate = base + "~" + std::to_string(i);
        if (!table.contains(candidate))
            return candidate;
    }
    throw Failure{"RESOURCE_LIMIT", "names"};
}
void pasteFragment(const Document &model, Patch &patch, const Obj &args, Arr &created, bool commit,
                   size_t &budget) {
    auto data = args["fragment"].toObject();
    require(data.size() == 3 && data.contains("geometry") && data.contains("layers") &&
                data.contains("blocks"),
            "fragment");
    auto size = data["geometry"].toArray().size();
    require(size > 0 && size <= 128 && patch.added.size() + size <= 1024 &&
                model.entities().size() + patch.added.size() + size <= 100000,
            "geometry", "RESOURCE_LIMIT");
    DocumentService source;
    auto file = source.native();
    file.remove("drafting");
    for (auto k : data.keys())
        file[k] = data.value(k);
    auto loaded = source.load(file);
    require(loaded["ok"].toBool(), "fragment");
    auto offset = point(args["delta"]);
    auto &defs = patch.newSettings.blocks;
    std::map<std::string, std::string> remap, layers;
    for (auto &[key, def] : source.model().drafting().blocks) {
        auto dest = availableName(defs, key);
        remap[key] = dest;
        defs[dest] = def;
    }
    require(defs.size() <= 128, "blocks", "RESOURCE_LIMIT");
    for (auto &[key, dest] : remap) {
        auto copy = std::make_shared<Definition>(*defs.at(dest));
        for (auto &shape : copy->members)
            if (auto b = std::get_if<Block>(&shape))
                b->name = remap.at(b->name);
        defs[dest] = copy;
    }
    validateBlocks(defs);
    std::map<int, int> ids;
    int assigned = model.nextId() + int(patch.added.size());
    for (auto &e : source.model().entities())
        ids[e.id] = assigned++;
    for (auto e : source.model().entities()) {
        if (!layers.contains(e.layer)) {
            auto style = source.model().layers().at(e.layer);
            auto dest = e.layer;
            if (patch.after.contains(dest)) {
                require(!patch.after.at(dest).locked, "layer", "LOCKED_LAYER");
                if (patch.after.at(dest) != style)
                    dest = availableName(patch.after, dest);
            }
            if (!patch.after.contains(dest)) {
                require(patch.after.size() < 128, "layers", "RESOURCE_LIMIT");
                patch.after[dest] = style;
                patch.newSettings.order.push_back(dest);
            }
            layers[e.layer] = dest;
        }
        e.layer = layers.at(e.layer);
        auto next = model.nextId() + int(patch.added.size());
        e.id = next;
        if (auto b = std::get_if<Block>(&e.shape))
            b->name = remap.at(b->name);
        if (auto mark = std::get_if<Annotation>(&e.shape); mark && mark->source) {
            require(!mark->orphan, "source", "INCOMPLETE_SELECTION");
            mark->source = ids.at(mark->source);
            if (mark->reference)
                mark->reference = ids.at(mark->reference);
            for (auto &id : mark->boundary)
                id = ids.at(id);
            for (auto &hole : mark->holes)
                hole = ids.at(hole);
        }
        std::visit(
            [&](auto &s) {
                translate(s, offset);
                require(s.valid(), "delta", "DEGENERATE_GEOMETRY");
            },
            e.shape);
        checkDrivers(e);
        resolveBlock(e, defs, budget);
        patch.added.push_back(std::move(e));
        created.append(commit ? identifier(next) : "preview:" + QString::number(next));
    }
}
} // namespace cad
