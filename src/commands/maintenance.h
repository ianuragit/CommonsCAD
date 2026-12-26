#pragma once
#include "drafting.h"
#include <set>

namespace cad {
// Resolve reachability on the staged drawing, including earlier operations in this batch.
inline Obj purgeUnused(const Document &model, Patch &patch, QString kind) {
    auto &d = patch.newSettings;
    std::set<std::string> layers{"0", d.isolate}, blocks;
    for (auto &[_, sheet] : d.sheets)
        for (auto &view : sheet->views)
            layers.insert(view.hidden.begin(), view.hidden.end());

    // Presets are copied at creation. Preserve a matching preset even on a literal
    // label, which never stores the dimension-only fields.
    std::set<QByteArray> labels, dimensions;
    auto appearance = [](const Annotation &a, bool literal) {
        auto style = presetStyle(a);
        style.remove("override");
        if (literal)
            for (auto key : {"tolerance", "decimalSeparator", "precision", "alternate", "plus",
                             "minus", "prefix", "suffix"})
                style.remove(key);
        return compact(style);
    };
    auto inspect = [&](const Entity &e) {
        layers.insert(e.layer);
        if (auto b = std::get_if<Block>(&e.shape))
            blocks.insert(b->name);
        if (auto a = std::get_if<Annotation>(&e.shape);
            a && !d.presets.empty() && a->type != "hatch" && a->type != "centerMark")
            (a->literal() ? labels : dimensions).insert(appearance(*a, a->literal()));
    };
    for (size_t i = 0; i < model.entities().size(); ++i)
        if (!patch.erased.contains(i))
            inspect(patch.changed.contains(i) ? patch.changed.at(i).second : model.entities()[i]);
    for (auto &e : patch.added)
        inspect(e);
    std::vector<std::string> pending(blocks.begin(), blocks.end());
    while (!pending.empty()) {
        auto name = pending.back();
        pending.pop_back();
        for (auto &part : d.blocks.at(name)->members)
            if (auto b = std::get_if<Block>(&part); b && blocks.insert(b->name).second)
                pending.push_back(b->name);
    }
    Obj report;
    auto clean = [&](QString category, auto &table, auto keep) {
        Arr names;
        if (kind == "all" || kind == category)
            std::erase_if(table, [&](const auto &item) {
                if (keep(item.first, item.second))
                    return false;
                names.append(QString::fromStdString(item.first));
                return true;
            });
        report[category] = names;
    };
    clean("layers", patch.after,
          [&](auto &name, auto &layer) { return layer.locked || layers.contains(name); });
    std::erase_if(d.order, [&](auto &key) { return !patch.after.contains(key); });
    clean("blocks", d.blocks, [&](auto &name, auto &) { return blocks.contains(name); });
    clean("styles", d.presets, [&](auto &, auto &a) {
        return dimensions.contains(appearance(*a, false)) || labels.contains(appearance(*a, true));
    });
    return report;
}

inline void reconnect(Entity &entity, int from, int to) {
    auto a = std::get_if<Annotation>(&entity.shape);
    require(a && a->source, "entity", "UNSUPPORTED_ENTITY");
    require(from != to && to != entity.id, "replacement");
    bool found = false;
    auto replace = [&](int &id) {
        if (id == from) {
            id = to;
            found = true;
        }
    };
    replace(a->source);
    replace(a->reference);
    for (auto &id : a->boundary)
        replace(id);
    for (auto &id : a->holes)
        replace(id);
    require(found, "previous");
}
} // namespace cad
