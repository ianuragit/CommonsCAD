#include "svg.h"
#include <QRegularExpression>
#include <QTransform>
#include <QXmlStreamReader>
namespace cad {
namespace {
struct Numbers {
    QStringView input;
    void spaces() {
        while (!input.empty() && input.front().isSpace())
            input = input.sliced(1);
    }
    bool more() {
        spaces();
        return !input.empty();
    }
    double number() {
        spaces();
        if (input.startsWith(',')) {
            input = input.sliced(1);
            spaces();
        }
        static const QRegularExpression decimal(
            QStringLiteral(R"(^[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[Ee][+-]?[0-9]+)?)"));
        auto match = decimal.matchView(input.left(64));
        require(match.hasMatch(), "SVG number");
        bool ok = false;
        double value = match.capturedView().toDouble(&ok);
        require(ok && std::abs(value) <= 1e9, "SVG number");
        input = input.sliced(match.capturedLength());
        return value;
    }
    Point pair() { return {number(), number()}; }
};
double dimension(QString value, bool physical = false) {
    if (physical) {
        require(value.endsWith("mm"), "SVG width and height must use mm");
        value.chop(2);
    }
    Numbers n{value};
    double size = n.number();
    require(!n.more(), "SVG units");
    return size;
}
struct Context {
    QString tag, stroke, fill = "black";
    double weight = 1;
    QTransform frame;
    Point map(Point point) const {
        auto result = frame.map(QPointF(point.x, point.y));
        return {result.x(), result.y()};
    }
    void transform(QStringView text) {
        Numbers ops{text};
        for (int count = 0; ops.more(); count++) {
            require(count < 16, "SVG transforms", "RESOURCE_LIMIT");
            auto i = ops.input.indexOf('('), j = ops.input.indexOf(')');
            require(i > 0 && j > i, "SVG transform");
            auto name = ops.input.left(i).trimmed();
            Numbers args{ops.input.sliced(i + 1, j - i - 1)};
            auto x = args.number();
            if (name == u"translate")
                frame.translate(x, args.more() ? args.number() : 0);
            else if (name == u"scale") {
                require(x > 0 && (!args.more() || args.number() == x), "SVG uniform scale");
                frame.scale(x, x);
            } else if (name == u"rotate") {
                Point center = args.more() ? args.pair() : Point{};
                frame.translate(center.x, center.y);
                frame.rotate(x);
                frame.translate(-center.x, -center.y);
            } else
                throw Failure{"UNSUPPORTED_ENTITY", "SVG transform"};
            require(!args.more(), "SVG transform");
            ops.input = ops.input.sliced(j + 1);
        }
    }
};
// Convert only explicit strokes. Never instantiate browser, image or SVG resource loaders.
struct Reader {
    Arr geometry;
    Layers layers{{"0", {}}};
    std::vector<Context> stack;
    void append(const Shape &shape, const std::string &layer) {
        require(geometry.size() < 100000, "SVG entities", "RESOURCE_LIMIT");
        auto e = Entity{int(geometry.size() + 1), shape, layer};
        geometry.append(describe(e));
    }
    // SVG endpoint-to-center conversion, followed by the page reflection.
    // CAD parameters increase counterclockwise, so a positive SVG sweep
    // starts at the mapped second endpoint.
    void arc(const Context &ctx, const std::string &layer, Point a, Point b, double rx, double ry,
             double rotation, bool large, bool sweep) {
        require(rx >= 0 && ry >= 0, "SVG radii");
        if (a.x == b.x && a.y == b.y)
            return;
        if (rx == 0 || ry == 0) {
            append(Line{ctx.map(a), ctx.map(b)}, layer);
            return;
        }
        double phi = std::remainder(rotation, 360.) * fullTurn / 360.;
        auto v = rotated((a - b) * .5, -phi);
        double length = std::hypot(v.x / rx, v.y / ry);
        require(length > 0 && std::isfinite(length), "SVG radii");
        if (length > 1) {
            rx *= length;
            ry *= length;
            length = 1;
        }
        auto shift = Point{v.y / ry, -v.x / rx} *
                     ((large == sweep ? -1 : 1) * std::sqrt((1 - length) * (1 + length)) / length);
        auto center = ctx.map((a + b) * .5 + rotated({rx * shift.x, ry * shift.y}, phi));
        double t1 = std::atan2(shift.y - v.y / ry, v.x / rx - shift.x);
        double t2 = std::atan2(shift.y + v.y / ry, -v.x / rx - shift.x);
        double start = sweep ? t2 : t1;
        double span = positiveAngle((sweep ? t1 : t2) - start);
        double axis = std::atan2(ctx.frame.m12(), ctx.frame.m11()) - phi;
        double scale = std::hypot(ctx.frame.m11(), ctx.frame.m12());
        require(span > 0 && span < fullTurn, "SVG arc");
        if (rx == ry)
            append(Arc{center, scale * rx, positiveAngle(axis + start), span}, layer);
        else
            append(Ellipse{center, scale * rx, scale * ry, axis, start, span}, layer);
    }
    void path(const Context &ctx, const std::string &layer, QStringView data) {
        Numbers args{data};
        Point at{}, start{};
        QChar op;
        bool started = false;
        while (args.more()) {
            if (args.input.front().isLetter()) {
                op = args.input.front();
                args.input = args.input.sliced(1);
            }
            bool relative = op.isLower();
            auto command = op.toUpper();
            auto pos = [&] { return args.pair() + (relative ? at : Point{}); };
            if (command == 'M') {
                start = at = pos();
                started = true;
                op = relative ? 'l' : 'L';
                continue;
            }
            require(started, "SVG path move");
            Point next = at;
            if (command == 'A') {
                auto rx = args.number(), ry = args.number(), rotation = args.number();
                auto flag = [&] {
                    args.spaces();
                    if (args.input.startsWith(',')) {
                        args.input = args.input.sliced(1);
                        args.spaces();
                    }
                    require(!args.input.empty() &&
                                (args.input.front() == '0' || args.input.front() == '1'),
                            "SVG arc flag");
                    bool value = args.input.front() == '1';
                    args.input = args.input.sliced(1);
                    return value;
                };
                bool large = flag(), sweep = flag();
                next = pos();
                arc(ctx, layer, at, next, rx, ry, rotation, large, sweep);
            } else if (command == 'Q' || command == 'C') {
                Arr controls{xy(ctx.map(at)), xy(ctx.map(pos()))};
                if (command == 'C')
                    controls.append(xy(ctx.map(pos())));
                next = pos();
                controls.append(xy(ctx.map(next)));
                append(construct("draw.bezier", {{"controls", controls}}), layer);
            } else {
                if (command == 'L')
                    next = pos();
                else if (command == 'H')
                    next.x = args.number() + (relative ? at.x : 0);
                else if (command == 'V')
                    next.y = args.number() + (relative ? at.y : 0);
                else if (command == 'Z') {
                    next = start;
                    op = {};
                } else
                    throw Failure{"UNSUPPORTED_ENTITY", "SVG path command"};
                if (command != 'Z' || (next - at).norm() > tolerance(at))
                    append(Line{ctx.map(at), ctx.map(next)}, layer);
            }
            at = next;
        }
    }
    void element(QXmlStreamReader &xml) {
        require(stack.size() < 24, "SVG nesting", "RESOURCE_LIMIT");
        require(xml.namespaceUri() == u"http://www.w3.org/2000/svg", "SVG namespace");
        Context ctx = stack.empty() ? Context{} : stack.back();
        auto tag = xml.name().toString();
        require(stack.empty() ? tag == "svg" : tag != "svg" && (ctx.tag == "g" || ctx.tag == "svg"),
                "SVG structure");
        ctx.tag = tag;
        QMap<QString, QString> attrs;
        for (auto &a : xml.attributes()) {
            require(a.namespaceUri().empty(), "SVG namespace");
            attrs[a.name().toString()] = a.value().toString().trimmed();
        }
        attrs.remove("id");
        if (attrs.contains("stroke"))
            ctx.stroke = attrs.take("stroke");
        if (attrs.contains("stroke-width"))
            ctx.weight = dimension(attrs.take("stroke-width"));
        if (attrs.contains("fill"))
            ctx.fill = attrs.take("fill");
        if (tag == "svg") {
            attrs.remove("version");
            double width = dimension(attrs.take("width"), true),
                   height = dimension(attrs.take("height"), true);
            auto view = attrs.take("viewBox");
            Numbers values{view};
            auto origin = values.pair(), size = values.pair();
            require(!values.more() && width > 0 && height > 0 && size.x > 0 && size.y > 0,
                    "SVG viewBox");
            double scale = std::min(width / size.x, height / size.y);
            ctx.frame.translate((width - scale * size.x) * .5, (height + scale * size.y) * .5);
            ctx.frame.scale(scale, -scale);
            ctx.frame.translate(-origin.x, -origin.y);
        } else if (attrs.contains("transform"))
            ctx.transform(attrs.take("transform"));
        if (tag != "g" && tag != "svg") {
            auto scale = std::hypot(ctx.frame.m11(), ctx.frame.m12());
            auto weight = ctx.weight * scale;
            require(weight >= .01 && weight <= 10, "SVG stroke-width");
            static const QRegularExpression color("^#[0-9a-fA-F]{6}$");
            require(color.match(ctx.stroke).hasMatch() && (ctx.fill == "none" || tag == "line"),
                    "SVG stroke or fill", "UNSUPPORTED_ENTITY");
            auto layer = QString("SVG-%1-%2")
                             .arg(ctx.stroke.mid(1), QString::number(weight, 'g', 17))
                             .toStdString();
            layers[layer].color = ctx.stroke.toStdString();
            layers[layer].lineweight = weight;
            require(layers.size() <= 128, "layers", "RESOURCE_LIMIT");
            auto attr = [&](QString name) {
                return attrs.contains(name) ? dimension(attrs.take(name)) : 0.;
            };
            auto coord = [&](QString x, QString y) { return Point{attr(x), attr(y)}; };
            if (tag == "line")
                append(Line{ctx.map(coord("x1", "y1")), ctx.map(coord("x2", "y2"))}, layer);
            else if (tag == "circle")
                append(Circle{ctx.map(coord("cx", "cy")), scale * attr("r")}, layer);
            else if (tag == "ellipse") {
                double angle = std::atan2(ctx.frame.m12(), ctx.frame.m11());
                append(Ellipse{ctx.map(coord("cx", "cy")), scale * attr("rx"), scale * attr("ry"),
                               angle, 0, fullTurn},
                       layer);
            } else if (tag == "rect") {
                auto a = coord("x", "y"), size = coord("width", "height");
                require(size.x > 0 && size.y > 0, "SVG rectangle");
                append(Polyline{{ctx.map(a), ctx.map(a + Point{size.x, 0}), ctx.map(a + size),
                                 ctx.map(a + Point{0, size.y})},
                                {},
                                true},
                       layer);
            } else if (tag == "polyline" || tag == "polygon") {
                auto points = attrs.take("points");
                Numbers list{points};
                Polyline p;
                p.closed = tag == "polygon";
                while (list.more()) {
                    require(p.vertices.size() < 256, "SVG vertices", "RESOURCE_LIMIT");
                    p.vertices.push_back(ctx.map(list.pair()));
                }
                append(p, layer);
            } else if (tag == "path")
                path(ctx, layer, attrs.take("d"));
            else
                throw Failure{"UNSUPPORTED_ENTITY", "SVG element"};
        }
        require(attrs.empty(), "SVG attributes", "UNSUPPORTED_ENTITY");
        stack.push_back(ctx);
    }
};
} // namespace
Obj parseSvg(const QByteArray &source, Obj blank) {
    QXmlStreamReader xml(source);
    xml.setEntityExpansionLimit(32);
    Reader reader;
    while (!xml.atEnd()) {
        auto token = xml.readNext();
        if (token == QXmlStreamReader::StartElement)
            reader.element(xml);
        else if (token == QXmlStreamReader::EndElement) {
            require(!reader.stack.empty(), "SVG structure");
            reader.stack.pop_back();
        } else
            require(token == QXmlStreamReader::StartDocument ||
                        token == QXmlStreamReader::EndDocument ||
                        token == QXmlStreamReader::Comment || xml.isWhitespace(),
                    "SVG content", "UNSUPPORTED_ENTITY");
    }
    require(!xml.hasError() && reader.stack.empty() && !reader.geometry.empty(), "SVG");
    blank.remove("drafting");
    blank["layers"] = layerData(reader.layers);
    blank["geometry"] = reader.geometry;
    return blank;
}
} // namespace cad
