#include "edit.h"
#include "geometry/contours.h"
#include "geometry/transform.h"
namespace cad {
EditResult editEntity(Entity &entity, QString name, const Obj &args, const Layers &layers) {
    EditResult result;
    auto &shape = entity.shape;
    if (name == "modify.attribute") {
        auto b = std::get_if<Block>(&shape);
        require(b, "entity", "UNSUPPORTED_ENTITY");
        auto tag = args["tag"].toString().toStdString();
        if (args["action"] == "set")
            b->attributes[tag] = args["value"].toString().toStdString();
        else
            require(b->attributes.erase(tag) == 1, "tag");
        return result;
    }
    if (name == "modify.hatch") {
        auto mark = std::get_if<Annotation>(&shape);
        require(mark && mark->type == "hatch", "entity", "UNSUPPORTED_ENTITY");
        setHatchPattern(*mark, args);
        return result;
    }
    if (name == "modify.text" || name == "modify.annotation") {
        auto a = std::get_if<Annotation>(&shape);
        require(a, "entity", "UNSUPPORTED_ENTITY");
        if (name == "modify.text") {
            require(a->literal(), "entity", "UNSUPPORTED_ENTITY");
            a->text = args["text"].toString().toStdString();
        } else
            applyStyle(*a, args["style"].toObject());
        return result;
    }
    if (auto a = std::get_if<Annotation>(&shape))
        require(name == "modify.layer" || (name == "modify.move" && a->type != "hatch"), "entity",
                "UNSUPPORTED_ENTITY");
    if (std::holds_alternative<Block>(shape))
        require(name != "modify.mirror", "entity", "UNSUPPORTED_ENTITY");
    auto line = std::get_if<Line>(&shape);
    auto circle = std::get_if<Circle>(&shape);
    auto arc = std::get_if<Arc>(&shape);
    auto poly = std::get_if<Polyline>(&shape);
    auto spline = std::get_if<Spline>(&shape);
    auto ellipse = std::get_if<Ellipse>(&shape);
    auto node = std::get_if<Node>(&shape);
    auto rect = std::get_if<Rectangle>(&shape);
    auto copy = [&](Shape next) {
        result.modified = false;
        result.copies.push_back({0, std::move(next), entity.layer});
    };
    auto center = point(args["center"]);
    if (name == "modify.stretch") {
        auto points = grips(shape);
        require(!points.empty(), "entity", "UNSUPPORTED_ENTITY");
        auto delta = point(args["delta"]);
        require(delta.norm() > 1e-8, "delta", "DEGENERATE_GEOMETRY");
        std::vector<bool> selected(points.size());
        for (auto v : args["indices"].toArray()) {
            size_t i = v.toInt();
            require(i < points.size() && !selected[i], "indices");
            selected[i] = true;
            points[i] = points[i] + delta;
        }
        if (line)
            *line = {points[0], points[1]};
        if (node)
            node->position = points[0];
        if (poly)
            poly->vertices = points;
        if (spline)
            spline->controls = points;
        if (rect)
            *rect = {points[0], points[1]};
        if (circle) {
            circle->center = points[0];
            if (selected[1] && !selected[0])
                circle->radius = (points[1] - points[0]).norm();
        }
    } else if (name == "modify.align") {
        auto p = point(args["sourceStart"]), q = point(args["targetStart"]);
        auto u = point(args["sourceEnd"]) - p, v = point(args["targetEnd"]) - q;
        require(u.norm() > tolerance(p) && v.norm() > tolerance(q), "reference",
                "DEGENERATE_GEOMETRY");
        shape = Similarity{p, std::atan2(cross(u, v), u.dot(v)),
                           args["resize"].toBool() ? v.norm() / u.norm() : 1}(shape);
        std::visit([&](auto &s) { translate(s, q - p); }, shape);
    } else if (name == "modify.explode") {
        std::vector<Shape> parts;
        if (auto b = std::get_if<Block>(&shape); b && b->resolved)
            parts = b->resolved->parts;
        else if (poly || rect)
            parts = edges(shape);
        require(!parts.empty(), "entity", "UNSUPPORTED_ENTITY");
        for (size_t i = 1; i < parts.size(); i++)
            copy(parts[i]);
        shape = parts.front();
        result.modified = true;
    } else if (name == "modify.copy" || name == "modify.move") {
        auto delta = point(args["delta"]);
        require(delta.norm() > 1e-8, "delta", "DEGENERATE_GEOMETRY");
        Shape next = shape;
        std::visit([&](auto &s) { translate(s, delta); }, next);
        if (name == "modify.copy")
            copy(next);
        else
            shape = next;
    } else if (name == "modify.rotate")
        shape = Similarity{center, args["angle"].toDouble()}(shape);
    else if (name == "modify.mirror") {
        auto origin = point(args["from"]), v = point(args["to"]) - origin;
        require(v.norm() > 1e-8, "to", "DEGENERATE_GEOMETRY");
        auto next = Similarity{origin, 2 * std::atan2(v.y, v.x), 1, true}(shape);
        if (args["keepOriginal"].toBool())
            copy(next);
        else
            shape = next;
    } else if (name == "modify.scale") {
        double k = args["factor"].toDouble();
        require(k > 0, "factor", "DEGENERATE_GEOMETRY");
        shape = Similarity{center, 0, k}(shape);
    } else if (name == "modify.array") {
        int rows = args["rows"].toInt(), cols = args["columns"].toInt();
        auto v = point(args["spacing"]);
        require(rows * cols <= 256, "rows", "RESOURCE_LIMIT");
        require(rows * cols > 1 && (cols == 1 || std::abs(v.x) > 1e-8) &&
                    (rows == 1 || std::abs(v.y) > 1e-8),
                "spacing", "DEGENERATE_GEOMETRY");
        for (int y = 0; y < rows; y++)
            for (int x = 0; x < cols; x++)
                if (x || y) {
                    Shape next = shape;
                    std::visit([&](auto &s) { translate(s, {x * v.x, y * v.y}); }, next);
                    copy(std::move(next));
                }
    } else if (name == "modify.polarArray") {
        double step = args["step"].toDouble();
        require(std::abs(step) > 1e-12, "step", "DEGENERATE_GEOMETRY");
        for (int i = 1; i < args["count"].toInt(); i++) {
            require(std::abs(std::remainder(i * step, fullTurn)) > 1e-12, "step");
            copy(Similarity{center, step * i}(shape));
        }
    } else if (name == "modify.polyCorner" && poly) {
        size_t index = args["index"].toInt(), n = poly->vertices.size();
        require(index < n && (poly->closed || (index && index + 1 < n)) && n < 256, "index");
        auto before = (index + n - 1) % n;
        require(!poly->bulge(before) && !poly->bulge(index), "index", "UNSUPPORTED_ENTITY");
        Entity a{1, poly->chord(before)}, b{2, poly->chord(index)};
        double d = args["size"].toDouble();
        bool fillet = args["operation"] == "fillet";
        auto link = corner(a, b, fillet ? "modify.fillet" : "modify.chamfer",
                           {{"firstEnd", "end"},
                            {"secondEnd", "start"},
                            {"radius", d},
                            {"firstDistance", d},
                            {"secondDistance", d}});
        double bulge = 0;
        if (fillet) {
            auto arc = std::get<Arc>(link.copies.front().shape);
            bulge = std::tan(arc.sweep / 4);
            if ((arc.start() - std::get<Line>(a.shape).end).norm() > tolerance(arc.center))
                bulge = -bulge;
        }
        poly->bulges.resize(poly->count());
        poly->bulges.insert(poly->bulges.begin() + index, bulge);
        poly->vertices[index] = std::get<Line>(a.shape).end;
        poly->vertices.insert(poly->vertices.begin() + index + 1, std::get<Line>(b.shape).start);
        require(simplePath(*poly), "size", "DEGENERATE_GEOMETRY");
    } else if (name == "modify.offset") {
        double d = args["distance"].toDouble();
        require(std::abs(d) > 1e-8, "distance", "DEGENERATE_GEOMETRY");
        if (poly) {
            auto path = offsetPath(*poly, d,
                                   args["join"] == "round"   ? Join::Round
                                   : args["join"] == "bevel" ? Join::Bevel
                                                             : Join::Miter);
            require(bool(path), "distance", "DEGENERATE_GEOMETRY");
            copy(*path);
        } else if (line) {
            auto next = *line;
            translate(next, normal(line->end - line->start) * (d / line->length()));
            copy(next);
        } else if (circle)
            copy(Circle{circle->center, circle->radius + d});
        else if (arc) {
            auto next = *arc;
            next.radius += d;
            copy(next);
        } else if (rect)
            copy(Rectangle{rect->low - Point{d, d}, rect->high + Point{d, d}});
        else
            throw Failure{"UNSUPPORTED_ENTITY", "entity"};
    } else if (name == "modify.layer") {
        auto dest = args["layer"].toString().toStdString();
        require(layers.contains(dest), "layer");
        require(!layers.at(dest).locked, "layer", "LOCKED_LAYER");
        entity.layer = dest;
    } else if (name == "modify.radius" && (arc || circle)) {
        (arc ? arc->radius : circle->radius) = args["radius"].toDouble();
    } else if (name == "modify.length" && (line || arc)) {
        double d = args["length"].toDouble();
        require(d > 1e-8, "length", "DEGENERATE_GEOMETRY");
        if (line)
            line->end = line->start + (line->end - line->start) * (d / line->length());
        else
            arc->sweep = d / arc->radius;
    } else if (name == "modify.split" && (line || arc || ellipse || spline)) {
        double f = args["fraction"].toDouble();
        require(f > 0 && f < 1, "fraction");
        if (spline) {
            auto halves = splitSpline(*spline, f);
            require(halves.has_value(), "fraction", "DEGENERATE_GEOMETRY");
            *spline = std::move(halves->first);
            copy(std::move(halves->second));
        } else if (ellipse) {
            auto second = *ellipse;
            ellipse->sweep *= f;
            second.startAngle = positiveAngle(second.startAngle + ellipse->sweep);
            second.sweep -= ellipse->sweep;
            copy(second);
        } else if (line) {
            Point p = line->start + (line->end - line->start) * f;
            copy(Line{p, line->end});
            line->end = p;
        } else {
            auto second = *arc;
            arc->sweep *= f;
            second.startAngle = positiveAngle(arc->startAngle + arc->sweep);
            second.sweep -= arc->sweep;
            copy(second);
        }
        result.modified = true;
    } else if (name == "modify.vertex" && (line || node || poly || spline || rect || circle)) {
        size_t index = args["index"].toInt();
        auto v = point(args["position"]);
        require(index < ((line || rect || circle) ? 2
                         : node                   ? 1
                         : spline                 ? spline->controls.size()
                                                  : poly->vertices.size()),
                "index");
        if (circle) {
            if (index)
                circle->radius = (v - circle->center).norm();
            else
                circle->center = v;
        } else if (rect)
            (index ? rect->high : rect->low) = v;
        else if (spline)
            spline->controls[index] = v;
        else if (node)
            node->position = v;
        else if (line)
            (index ? line->end : line->start) = v;
        else
            poly->vertices[index] = v;
    } else if (poly && name == "modify.bulge") {
        size_t i = args["index"].toInt();
        require(i < poly->count(), "index");
        poly->bulges.resize(poly->count());
        poly->bulges[i] = args["bulge"].toDouble();
    } else if (poly && name == "modify.insertVertex") {
        size_t i = args["index"].toInt();
        double f = args["fraction"].toDouble();
        require(i < poly->count(), "index");
        require(f > 0 && f < 1, "fraction");
        auto [a, b] = poly->chord(i);
        auto p = a + (b - a) * f;
        double k = poly->bulge(i);
        if (k) {
            auto arc = poly->curve(i);
            p = arc.at(arc.startAngle + arc.sweep * (k > 0 ? f : 1 - f));
        }
        poly->vertices.insert(poly->vertices.begin() + i + 1, p);
        if (!poly->bulges.empty()) {
            poly->bulges[i] = std::tan(std::atan(k) * f);
            poly->bulges.insert(poly->bulges.begin() + i + 1, std::tan(std::atan(k) * (1 - f)));
        }
    } else if (poly && name == "modify.removeVertex") {
        size_t i = args["index"].toInt(), n = poly->vertices.size();
        require(i < n && n > 2, "index");
        auto prev = (i + n - 1) % n;
        require((i >= poly->count() || !poly->bulge(i)) &&
                    (prev >= poly->count() || !poly->bulge(prev)),
                "index", "UNSUPPORTED_ENTITY");
        if (!poly->bulges.empty())
            poly->bulges.erase(poly->bulges.begin() + std::min(i, poly->count() - 1));
        poly->vertices.erase(poly->vertices.begin() + i);
    } else if (name == "modify.close" && poly) {
        poly->closed = args["closed"].toBool();
        if (!poly->bulges.empty())
            poly->bulges.resize(poly->count(), 0.);
    } else if (name == "modify.reverse" && (line || poly || spline)) {
        if (line)
            std::swap(line->start, line->end);
        else if (spline) {
            std::reverse(spline->controls.begin(), spline->controls.end());
            std::reverse(spline->weights.begin(), spline->weights.end());
            auto &k = spline->knots;
            std::reverse(k.begin(), k.end());
            double high = k.front(), low = k.back();
            for (auto &u : k)
                u = low + (high - u);
        } else {
            std::reverse(poly->vertices.begin(), poly->vertices.end());
            auto &bulges = poly->bulges;
            if (!bulges.empty()) {
                std::reverse(bulges.begin(), bulges.end());
                if (poly->closed)
                    std::rotate(bulges.begin(), bulges.begin() + 1, bulges.end());
                for (auto &b : bulges)
                    b = -b;
            }
        }
    } else
        throw Failure{"UNSUPPORTED_ENTITY", "entity"};
    auto check = [](const Shape &candidate) {
        require(std::visit([](const auto &s) { return s.valid(); }, candidate), "args",
                "DEGENERATE_GEOMETRY");
    };
    check(shape);
    for (auto &item : result.copies)
        check(item.shape);
    return result;
}
} // namespace cad
