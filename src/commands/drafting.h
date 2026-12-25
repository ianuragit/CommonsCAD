#pragma once
#include "geometry.h"
#include "network.h"
namespace cad {
inline Obj sheetData(const std::string &name, const Sheet &sheet) {
    Arr views;
    for (auto &v : sheet.views) {
        Arr hidden;
        for (auto &id : v.hidden)
            hidden.append(QString::fromStdString(id));
        views.append(Obj{{"corner", xy(v.corner)},
                         {"size", xy(v.size)},
                         {"center", xy(v.center)},
                         {"scale", v.scale},
                         {"locked", v.locked},
                         {"hidden", hidden}});
    }
    return {{"name", QString::fromStdString(name)},
            {"paper", xy(sheet.paper)},
            {"margin", sheet.margin},
            {"title", QString::fromStdString(sheet.title)},
            {"mono", sheet.mono},
            {"border", sheet.border},
            {"views", views}};
}
inline void setSheet(Drafting &d, const Obj &args, const Layers &layers) {
    auto label = args["name"].toString();
    checkLayer(label);
    auto key = label.toStdString();
    auto old = d.sheets.contains(key) ? d.sheets.at(key) : nullptr;
    require(old || d.sheets.size() < 16, "layouts", "RESOURCE_LIMIT");
    auto sheet = std::make_shared<Sheet>();
    auto paper = sheet->paper = point(args["paper"]);
    double margin = sheet->margin = args["margin"].toDouble();
    sheet->border = args["border"].toBool();
    sheet->mono = args["mono"].toBool();
    sheet->title = args["title"].toString().toStdString();
    require(paper.x >= 25 && paper.x <= 2000 && paper.y >= 25 && paper.y <= 2000 && margin >= 0,
            "paper");
    for (auto row : args["views"].toArray()) {
        auto data = row.toObject();
        auto c = point(data["corner"]), s = point(data["size"]);
        require(c.x >= margin && c.y >= margin && s.x >= 1 && s.y >= 1 &&
                    c.x + s.x <= paper.x - margin &&
                    c.y + s.y <= paper.y - margin - (sheet->title.empty() ? 0 : 10),
                "views");
        Viewport v{c, s, point(data["center"]), data["scale"].toDouble(), data["locked"].toBool(),
                   {}};
        for (auto id : data["hidden"].toArray()) {
            auto layer = id.toString().toStdString();
            require(layers.contains(layer), "hidden");
            v.hidden.push_back(layer);
        }
        sheet->views.push_back(std::move(v));
    }
    if (old)
        for (size_t i = 0; i < old->views.size(); ++i)
            if (old->views[i].locked)
                require(i < sheet->views.size() && old->views[i].scale == sheet->views[i].scale,
                        "views.locked");
    d.sheets[key] = sheet;
}
inline void setCollection(Drafting &d, const QString &command, const Obj &args) {
    auto label = args["name"].toString();
    checkLayer(label);
    auto name = label.toStdString();
    if (command == "view.define") {
        auto center = point(args["center"]);
        require(d.cameras.contains(name) || d.cameras.size() < 64, "views", "RESOURCE_LIMIT");
        d.cameras[name] = {center.x, center.y, args["pixelsPerMm"].toDouble()};
        return;
    }
    std::vector<int> ids;
    for (auto id : args["ids"].toArray())
        ids.push_back(entityNumber(id));
    std::sort(ids.begin(), ids.end());
    require(std::adjacent_find(ids.begin(), ids.end()) == ids.end(), "ids");
    if (ids.empty())
        require(d.groups.erase(name) == 1, "name");
    else {
        require(d.groups.contains(name) || d.groups.size() < 128, "groups", "RESOURCE_LIMIT");
        d.groups[name] = std::move(ids);
    }
}
inline void definePreset(Drafting &d, const Obj &args) {
    auto label = args["name"].toString();
    checkLayer(label);
    auto name = label.toStdString();
    require(d.presets.contains(name) || d.presets.size() < 64, "styles", "RESOURCE_LIMIT");
    auto a = std::make_shared<Annotation>();
    a->type = "horizontal";
    applyStyle(*a, args["style"].toObject());
    require(a->overrideText.empty(), "override");
    d.presets[name] = a;
}
inline Obj presetStyle(const Annotation &a) {
    auto style = annotationData(a).value("style").toObject();
    style["height"] = a.height;
    return style;
}
inline Obj settings(const Drafting &d) {
    Arr order, frames;
    for (auto &key : d.order)
        order.append(QString::fromStdString(key));
    for (auto &[name, frame] : d.frames)
        frames.append(Obj{{"name", QString::fromStdString(name)},
                          {"origin", xy(frame.origin)},
                          {"angle", frame.angle}});
    Obj result{{"order", order},
               {"isolated", QString::fromStdString(d.isolate)},
               {"active", QString::fromStdString(d.active)},
               {"frames", frames}};
    Arr styles;
    for (auto &[name, a] : d.presets)
        styles.append(Obj{{"name", QString::fromStdString(name)}, {"style", presetStyle(*a)}});
    if (!styles.empty())
        result["styles"] = styles;
    Arr groups, cameras;
    for (auto &[name, members] : d.groups) {
        Arr ids;
        for (auto id : members)
            ids.append(identifier(id));
        groups.append(Obj{{"name", QString::fromStdString(name)}, {"ids", ids}});
    }
    for (auto &[name, v] : d.cameras)
        cameras.append(Obj{{"name", QString::fromStdString(name)},
                           {"center", Arr{v[0], v[1]}},
                           {"pixelsPerMm", v[2]}});
    if (!groups.empty())
        result["groups"] = groups;
    if (!cameras.empty())
        result["views"] = cameras;
    if (d.network != sketch::Network{})
        result["network"] = networkData(d.network);
    if (!d.sheets.empty()) {
        Arr layouts;
        for (auto &[name, sheet] : d.sheets)
            layouts.append(sheetData(name, *sheet));
        result["layouts"] = layouts;
    }
    return result;
}
inline void setFrame(Drafting &d, const Obj &args) {
    auto name = args["name"].toString();
    checkLayer(name);
    auto key = name.toStdString();
    require(key != "World", "name");
    require(d.frames.size() < 32 || d.frames.contains(key), "frames", "RESOURCE_LIMIT");
    auto angle = args["angle"].toDouble();
    require(std::abs(angle) <= fullTurn, "angle");
    d.frames[key] = {point(args["origin"]), angle};
    d.active = key;
}
inline Drafting readSettings(const Obj &input, const Layers &layers) {
    Drafting result;
    result.order.clear();
    for (auto value : input["order"].toArray()) {
        auto key = value.toString().toStdString();
        require(layers.contains(key) &&
                    std::find(result.order.begin(), result.order.end(), key) == result.order.end(),
                "order");
        result.order.push_back(key);
    }
    require(result.order.size() == layers.size(), "order");
    result.isolate = input["isolated"].toString().toStdString();
    require(result.isolate.empty() || layers.contains(result.isolate), "isolated");
    for (auto value : input["frames"].toArray()) {
        validate(value, schema("ucs.define")["inputSchema"].toObject(), "frames.");
        setFrame(result, value.toObject());
    }
    result.active = input["active"].toString().toStdString();
    require(result.active == "World" || result.frames.contains(result.active), "active");
    for (auto row : input["layouts"].toArray()) {
        validate(row, schema("layout.define")["inputSchema"].toObject(), "layouts.");
        setSheet(result, row.toObject(), layers);
    }
    for (auto k : {"groups", "views"}) {
        QString command = QString(k) == "groups" ? "group.set" : "view.define";
        for (auto row : input[k].toArray()) {
            validate(row, schema(command)["inputSchema"].toObject(), k);
            setCollection(result, command, row.toObject());
        }
    }
    for (auto row : input["styles"].toArray()) {
        validate(row, schema("style.define")["inputSchema"].toObject(), "styles.");
        definePreset(result, row.toObject());
    }
    if (input.contains("network"))
        loadNetwork(result.network, input["network"].toObject());
    require(input == settings(result), "drafting");
    return result;
}
inline Obj organize(Patch &patch, const QString &name, const Obj &args) {
    auto &d = patch.newSettings;
    auto label = args["name"].toString();
    auto key = label.toStdString();
    if (name == "group.set" || name == "view.define")
        setCollection(d, name, args);
    else if (name == "layout.define")
        setSheet(d, args, patch.after);
    else if (name == "ucs.define")
        setFrame(d, args);
    else if (name == "ucs.activate") {
        require(key == "World" || d.frames.contains(key), "name");
        d.active = key;
    } else {
        require(patch.after.contains(key), "name");
        if (name == "layer.order") {
            auto pos = args["index"].toInt();
            require(pos >= 0 && pos < int(d.order.size()), "index");
            std::erase(d.order, key);
            d.order.insert(d.order.begin() + pos, key);
        } else {
            if (args["enabled"].toBool()) {
                auto &layer = patch.after.at(key);
                require(layer.visible && !layer.frozen, "name", "HIDDEN_LAYER");
                d.isolate = key;
            } else
                d.isolate.clear();
        }
    }
    return {{"name", label}};
}
} // namespace cad
