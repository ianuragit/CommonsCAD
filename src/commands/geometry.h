#pragma once
#include "document/document.h"
#include "registry.h"
namespace cad {
inline Arr xy(Point p) { return {p.x, p.y}; }
inline Point point(Value v) {
    auto a = v.toArray();
    if (a.size() != 2)
        return {};
    return {a.at(0).toDouble(), a.at(1).toDouble()};
}
inline QString identifier(int id) { return "e" + QString::number(id); }
inline void applyStyle(Annotation &a, const Obj &s) {
    a.family = s["family"].toString().toStdString();
    a.align = s["align"].toString("left").toStdString();
    a.rotation = s["rotation"].toDouble();
    a.mask = s["mask"].toBool();
    a.precision = s["precision"].toInt(3);
    a.arrow = s["arrow"].toDouble(2.5);
    a.prefix = s["prefix"].toString().toStdString();
    a.suffix = s["suffix"].toString().toStdString();
    a.overrideText = s["override"].toString().toStdString();
    a.plus = s["plus"].toDouble();
    a.minus = s["minus"].toDouble();
    a.alternate = s["alternate"].toBool();
    a.arrowType = s.value("arrowType").toString("open").toStdString();
    a.comma = s.value("decimalSeparator") == "comma";
    a.limits = s.value("tolerance") == "limits";
    a.height = s["height"].toDouble(a.height);
    require(a.type != "hatch" && a.type != "centerMark", "style", "UNSUPPORTED_ENTITY");
    if (a.literal())
        for (auto k : {"tolerance", "decimalSeparator", "precision", "plus", "minus", "alternate",
                       "override", "prefix", "suffix"})
            require(!s.contains(k), k);
    if (a.angular())
        require(!a.alternate, "alternate");
}
inline void setHatchPattern(Annotation &mark, const Obj &args) {
    mark.text = args["pattern"].toString().toStdString();
    mark.origin = point(args.value("origin"));
    mark.pat.clear();
    mark.families.clear();
    const bool custom = mark.text == "custom";
    require(args.contains("pat") == custom, "pat");
    mark.angle = args.value("angle").toDouble(custom ? 0 : fullTurn / 8);
    mark.spacing = args.value("spacing").toDouble(3);
    if (!custom)
        return;
    auto source = args["pat"].toString();
    bool header = false;
    for (auto raw : source.split('\n')) {
        auto row = raw.section(';', 0, 0).trimmed();
        if (row.isEmpty())
            continue;
        if (row.startsWith('*')) {
            require(!header && mark.families.empty() && row.size() > 1, "pat");
            header = true;
            continue;
        }
        auto fields = row.split(',');
        require(fields.size() == 5, "pat");
        require(mark.families.size() < 8, "pat", "RESOURCE_LIMIT");
        double v[5];
        for (int i = 0; i < 5; ++i) {
            bool ok;
            v[i] = fields.at(i).trimmed().toDouble(&ok);
            require(ok && std::isfinite(v[i]) && std::abs(v[i]) <= 1e6, "pat");
        }
        // Delta X shifts a continuous infinite line along itself.
        require(std::abs(v[4]) >= .0001, "pat");
        mark.families.push_back(
            {std::remainder(v[0], 360.) * fullTurn / 360, {v[1], v[2]}, std::abs(v[4])});
    }
    require(!mark.families.empty(), "pat");
    mark.pat = source.toStdString();
    mark.spacing = args.value("spacing").toDouble(mark.families.front().spacing);
    require(mark.spacing >= .001 && mark.spacing <= 10000, "spacing");
    auto factor = mark.spacing / mark.families.front().spacing;
    for (auto &f : mark.families) {
        f.origin = rotated(f.origin * factor, mark.angle);
        f.angle += mark.angle;
        f.spacing *= factor;
        require((mark.origin + f.origin).valid() && f.spacing > 1e-8 && f.spacing <= 1e6, "pat");
    }
}
inline Obj annotationData(const Annotation &a) {
    if (a.type == "centerMark")
        return {{"entity", identifier(a.source)}};
    if (a.type == "hatch") {
        Arr holes;
        for (auto id : a.holes)
            holes.append(identifier(id));
        Obj row{{"entity", identifier(a.source)},
                {"pattern", QString::fromStdString(a.text)},
                {"holes", holes},
                {"origin", xy(a.origin)},
                {"angle", a.angle},
                {"spacing", a.spacing}};
        if (!a.pat.empty())
            row["pat"] = QString::fromStdString(a.pat);
        Arr boundary;
        for (auto id : a.boundary)
            boundary.append(identifier(id));
        if (!boundary.empty())
            row["boundary"] = boundary;
        return row;
    }
    Obj row{{"position", xy(a.position)}}, s;
    if (a.literal()) {
        row["text"] = QString::fromStdString(a.text);
        row["height"] = a.height;
        if (a.type == "leader") {
            Arr tips;
            for (auto v : a.tips)
                tips.append(xy(v));
            row["tips"] = tips;
            row["symbol"] = QString::fromStdString(a.symbol);
        }
    } else {
        row["entity"] = identifier(a.source);
        if (a.type == "angle")
            row["other"] = identifier(a.reference);
        if (a.chain())
            row["vertex"] = a.vertex;
        if (a.type == "rotated" || a.chain())
            row["axis"] = a.axis;
        if (a.height != 3)
            s["height"] = a.height;
    }
    if (a.precision != 3)
        s["precision"] = a.precision;
    if (a.arrow != 2.5)
        s["arrow"] = a.arrow;
    if (a.arrowType != "open")
        s["arrowType"] = QString::fromStdString(a.arrowType);
    if (a.comma)
        s["decimalSeparator"] = "comma";
    if (a.limits)
        s["tolerance"] = "limits";
    if (a.plus)
        s["plus"] = a.plus;
    if (a.minus)
        s["minus"] = a.minus;
    if (a.rotation)
        s["rotation"] = a.rotation;
    if (a.alternate)
        s["alternate"] = true;
    if (a.mask)
        s["mask"] = true;
    if (a.align != "left")
        s["align"] = QString::fromStdString(a.align);
    if (!a.family.empty())
        s["family"] = QString::fromStdString(a.family);
    if (!a.prefix.empty())
        s["prefix"] = QString::fromStdString(a.prefix);
    if (!a.suffix.empty())
        s["suffix"] = QString::fromStdString(a.suffix);
    if (!a.overrideText.empty())
        s["override"] = QString::fromStdString(a.overrideText);
    if (!s.empty())
        row["style"] = s;
    return row;
}
inline Obj parameters(const Shape &shape) {
    if (auto b = std::get_if<Block>(&shape)) {
        Obj item{{"name", QString::fromStdString(b->name)},
                 {"position", xy(b->position)},
                 {"angle", b->angle},
                 {"scale", b->scale}};
        Arr attributes;
        for (auto &[tag, value] : b->attributes)
            attributes.append(Obj{{"tag", QString::fromStdString(tag)},
                                  {"value", QString::fromStdString(value)}});
        if (!attributes.empty())
            item["attributes"] = attributes;
        return item;
    }
    if (auto c = std::get_if<Construction>(&shape))
        return {{"start", xy(c->start)}, {"end", xy(c->end)}};
    if (auto a = std::get_if<Annotation>(&shape))
        return annotationData(*a);
    if (auto l = std::get_if<Line>(&shape))
        return {{"start", xy(l->start)}, {"end", xy(l->end)}};
    if (auto r = std::get_if<Rectangle>(&shape))
        return {{"min", xy(r->low)}, {"max", xy(r->high)}};
    if (auto n = std::get_if<Node>(&shape))
        return {{"position", xy(n->position)}};
    if (auto arc = std::get_if<Arc>(&shape))
        return {{"center", xy(arc->center)},
                {"radius", arc->radius},
                {"startAngle", arc->startAngle},
                {"sweep", arc->sweep}};
    if (auto s = std::get_if<Spline>(&shape)) {
        Arr controls, weights, knots;
        for (auto p : s->controls)
            controls.append(xy(p));
        for (auto w : s->weights)
            weights.append(w);
        for (auto k : s->knots)
            knots.append(k);
        return {
            {"degree", s->degree}, {"controls", controls}, {"weights", weights}, {"knots", knots}};
    }
    if (auto poly = std::get_if<Polyline>(&shape)) {
        Arr vertices, bulges;
        for (auto p : poly->vertices)
            vertices.append(xy(p));
        for (auto b : poly->bulges)
            bulges.append(b);
        return {{"vertices", vertices}, {"bulges", bulges}, {"closed", poly->closed}};
    }
    if (auto e = std::get_if<Ellipse>(&shape))
        return {
            {"center", xy(e->center)},     {"rx", e->rx},      {"ry", e->ry}, {"angle", e->angle},
            {"startAngle", e->startAngle}, {"sweep", e->sweep}};
    auto c = std::get<Circle>(shape);
    return {{"center", xy(c.center)}, {"radius", c.radius}};
}
inline QString kind(const Shape &shape) {
    if (std::holds_alternative<Block>(shape))
        return "block";
    if (auto c = std::get_if<Construction>(&shape))
        return c->ray ? "ray" : "xline";
    if (auto a = std::get_if<Annotation>(&shape))
        return (!a->dimension() ? "" : QString("dimension.")) + QString::fromStdString(a->type);
    if (std::holds_alternative<Spline>(shape))
        return "spline";
    if (std::holds_alternative<Polyline>(shape))
        return "polyline";
    if (std::holds_alternative<Ellipse>(shape))
        return "ellipse";
    if (std::holds_alternative<Node>(shape))
        return "point";
    if (std::holds_alternative<Arc>(shape))
        return "arc";
    return std::holds_alternative<Line>(shape)     ? "line"
           : std::holds_alternative<Circle>(shape) ? "circle"
                                                   : "rectangle";
}
inline Obj describe(const Entity &entity) {
    Obj data = parameters(entity.shape);
    data["type"] = kind(entity.shape);
    data["layer"] = QString::fromStdString(entity.layer);
    data["id"] = identifier(entity.id);
    if (!entity.drivers.empty()) {
        Obj drivers;
        for (auto &[key, value] : entity.drivers)
            drivers[QString::fromStdString(key)] = value;
        data["constraints"] = drivers;
    }
    return data;
}
inline Obj layerData(const Layers &layers) {
    Obj result;
    for (auto &[name, state] : layers)
        result[QString::fromStdString(name)] =
            Obj{{"visible", state.visible},
                {"locked", state.locked},
                {"frozen", state.frozen},
                {"printable", state.printable},
                {"color", QString::fromStdString(state.color)},
                {"pattern", QString::fromStdString(state.pattern)},
                {"lineweight", state.lineweight},
                {"opacity", state.opacity}};
    return result;
}
inline void checkLayer(QString name) {
    require(!name.trimmed().isEmpty() && name.size() <= 48 && name == name.trimmed() &&
                name == QString::fromUtf8(name.toUtf8()),
            "layer");
    for (auto c : name)
        require(c.isPrint(), "layer");
}
inline void style(Layer &layer, const Obj &args) {
    auto color = args["color"].toString();
    require(color.size() == 7 && color.front() == '#', "color");
    for (auto c : color.mid(1))
        require(QString("0123456789abcdefABCDEF").contains(c), "color");
    layer.color = color.toStdString();
    layer.pattern = args["pattern"].toString().toStdString();
    layer.frozen = args["frozen"].toBool();
    layer.printable = args["printable"].toBool();
    layer.lineweight = args["lineweight"].toDouble();
    layer.opacity = args["opacity"].toDouble();
}
Shape profile(QString name, const Obj &args);
inline int entityNumber(Value v) {
    auto id = v.toString().mid(1).toInt();
    require(id > 0 && identifier(id) == v, "entity");
    return id;
}
inline QString creationCommand(QString kind) {
    return (kind.startsWith("dimension.") ? "annotate." : "draw.") + kind;
}
inline Shape construct(QString command, Obj args) {
    validate(args, schema(command)["inputSchema"].toObject(), "args.");
    Shape shape;
    if (command == "draw.leader" || command == "draw.centerMark" || command == "draw.holeCallout" ||
        command == "draw.text" || command == "draw.hatch" ||
        command.startsWith("annotate.dimension.")) {
        Annotation mark;
        mark.type = command.section('.', -1).toStdString();
        mark.position = point(args["position"]);
        mark.vertex = args.value("vertex").toInt();
        if (mark.type == "angle")
            mark.reference = entityNumber(args.value("other"));
        mark.axis = args.value("axis").toDouble();
        if (mark.type == "leader") {
            for (auto t : args["tips"].toArray())
                mark.tips.push_back(point(t));
            mark.symbol = args["symbol"].toString().toStdString();
        }
        if (mark.literal()) {
            mark.text = args["text"].toString().toStdString();
            mark.height = args["height"].toDouble();
        } else {
            mark.source = entityNumber(args["entity"]);
            if (mark.type == "hatch") {
                setHatchPattern(mark, args);
                for (auto v : args["boundary"].toArray())
                    mark.boundary.push_back(entityNumber(v));
                for (auto hole : args["holes"].toArray())
                    mark.holes.push_back(entityNumber(hole));
            }
        }
        if (args.contains("style"))
            applyStyle(mark, args.value("style").toObject());
        shape = mark;
    } else if (command == "draw.block") {
        checkLayer(args["name"].toString());
        shape = Block{args["name"].toString().toStdString(), point(args["position"]),
                      args["angle"].toDouble(), args["scale"].toDouble()};
        auto &attributes = std::get<Block>(shape).attributes;
        for (auto v : args.value("attributes").toArray()) {
            auto row = v.toObject();
            require(attributes
                        .emplace(row["tag"].toString().toStdString(),
                                 row["value"].toString().toStdString())
                        .second,
                    "attributes.tag");
        }
    } else if (command == "draw.line")
        shape = Line{point(args["start"]), point(args["end"])};
    else if (command == "draw.point")
        shape = Node{point(args["position"])};
    else if (command == "draw.arc")
        shape = Arc{point(args["center"]), args["radius"].toDouble(), args["startAngle"].toDouble(),
                    args["sweep"].toDouble()};
    else if (command == "draw.circle")
        shape = Circle{point(args["center"]), args["radius"].toDouble()};
    else if (command == "draw.rectangle")
        shape = Rectangle{point(args["min"]), point(args["max"])};
    else
        shape = profile(command, args);
    require(std::visit([](auto s) { return s.valid(); }, shape), "args", "DEGENERATE_GEOMETRY");
    return shape;
}
} // namespace cad
