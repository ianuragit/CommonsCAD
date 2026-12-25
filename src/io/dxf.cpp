#include "dxf.h"
#include <QMap>
namespace cad {
namespace {
struct Reader {
    QByteArrayView input;
    int code = -1;
    QByteArrayView value;
    QByteArrayView line() {
        auto i = input.indexOf('\n');
        if (i == -1)
            i = input.size();
        require(i <= 4096, "DXF line", "RESOURCE_LIMIT");
        auto s = input.first(i).trimmed();
        input = input.sliced(std::min(input.size(), i + 1));
        return s;
    }
    void next() {
        bool ok = false;
        code = line().toInt(&ok);
        require(ok && code >= 0 && code <= 1071 && !input.empty(), "DXF group");
        value = line();
    }
    void expect(int tag, QByteArrayView text) {
        require(code == tag && value == text, "DXF structure");
        next();
    }
    static double number(QByteArrayView text) {
        bool ok = false;
        auto n = text.toDouble(&ok);
        require(ok && std::isfinite(n), "DXF number");
        return n;
    }
    Obj entity(double factor, Obj &layers) {
        auto type = value;
        require(type == "LINE" || type == "POINT" || type == "CIRCLE" || type == "ARC" ||
                    type == "LWPOLYLINE" || type == "ELLIPSE",
                QString::fromLatin1(type.first(std::min<qsizetype>(type.size(), 32))),
                "UNSUPPORTED_ENTITY");
        next();
        QMap<int, double> tags;
        QString layer = "0";
        Arr vertices, bulges;
        while (code != 0) {
            if (code == 8) {
                layer = QString::fromLatin1(value);
                checkLayer(layer);
                require(value.isValidUtf8() && layer.toUtf8() == value, "DXF layer encoding");
            } else if (code == 67 || code == 30 || code == 31 || code == 38 || code == 39 ||
                       code == 210 || code == 220 || code == 230 || code == 43 || code == 60 ||
                       (type == "LWPOLYLINE" && (code == 40 || code == 41))) {
                require(number(value) == (code == 230 ? 1 : 0), "DXF plane, width or visibility",
                        "UNSUPPORTED_ENTITY");
            } else if (type == "LWPOLYLINE" && (code == 10 || code == 20 || code == 42)) {
                if (code == 10) {
                    require(vertices.size() < 4096 &&
                                (vertices.empty() || vertices.last().toArray().size() == 2),
                            "DXF vertex");
                    vertices.append(Arr{number(value) * factor});
                    bulges.append(0);
                } else {
                    require(!vertices.empty(), "DXF vertex");
                    auto v = vertices.last().toArray();
                    if (code == 20) {
                        require(v.size() == 1, "DXF vertex");
                        v.append(number(value) * factor);
                        vertices[vertices.size() - 1] = v;
                    } else
                        bulges[bulges.size() - 1] = number(value);
                }
            } else if (code == 10 || code == 11 || code == 20 || code == 21 || code == 40 ||
                       code == 41 || code == 42 || code == 50 || code == 51 || code == 70 ||
                       code == 90) {
                require(!tags.contains(code), "DXF duplicate group");
                tags[code] = number(value);
            }
            next();
        }
        if (!layers.contains(layer)) {
            require(layers.size() < 128, "layers", "RESOURCE_LIMIT");
            layers[layer] = Obj{{"visible", true}, {"locked", false}};
        }
        Obj item{{"layer", layer}};
        auto get = [&](int tag) {
            require(tags.contains(tag), "DXF group " + QString::number(tag));
            return tags.value(tag);
        };
        auto xyAt = [&](int k) { return Point{get(k) * factor, get(k + 10) * factor}; };
        if (type == "LWPOLYLINE") {
            auto flags = tags.value(70);
            require(flags == 0 || flags == 1 || flags == 128 || flags == 129, "DXF flags");
            bool closed = int(flags) & 1;
            require(get(90) == vertices.size() && !vertices.empty() &&
                        vertices.last().toArray().size() == 2,
                    "DXF count");
            if (!closed)
                bulges.removeLast();
            item["type"] = "polyline";
            item["vertices"] = vertices;
            item["bulges"] = bulges;
            item["closed"] = closed;
        } else if (type == "LINE") {
            item["type"] = "line";
            item["start"] = xy(xyAt(10));
            item["end"] = xy(xyAt(11));
        } else if (type == "POINT") {
            item["type"] = "point";
            item["position"] = xy(xyAt(10));
        } else {
            item["center"] = xy(xyAt(10));
            if (type == "ELLIPSE") {
                auto axis = xyAt(11);
                item["type"] = "ellipse";
                item["angle"] = std::atan2(axis.y, axis.x);
                item["rx"] = axis.norm();
                item["ry"] = axis.norm() * get(40);
                item["startAngle"] = get(41);
                item["sweep"] = get(42) == fullTurn && get(41) == 0
                                    ? fullTurn
                                    : positiveAngle(get(42) - get(41));
            } else {
                item["radius"] = get(40) * factor;
                item["type"] = "circle";
                if (type == "ARC") {
                    item["type"] = "arc";
                    item["startAngle"] = get(50) * fullTurn / 360;
                    item["sweep"] = positiveAngle((get(51) - get(50)) * fullTurn / 360);
                }
            }
        }
        return item;
    }
};
} // namespace
Obj parseDxf(const QByteArray &source, Obj blank) {
    Reader r{source, -1, {}};
    r.next();
    QByteArrayView version;
    double factor = 0;
    Arr geometry;
    Obj layers = blank["layers"].toObject();
    bool found = false;
    while (r.code == 0 && r.value == "SECTION") {
        r.next();
        require(r.code == 2, "DXF section");
        auto section = r.value;
        r.next();
        if (section == "ENTITIES") {
            require(!found && (version == "AC1015" || version == "AC1027" || version == "AC1009"),
                    "DXF version", "UNSUPPORTED_VERSION");
            require(factor > 0, "$INSUNITS", "DXF_UNITS");
            found = true;
            while (r.code == 0 && r.value != "ENDSEC") {
                require(geometry.size() < 100000, "geometry", "RESOURCE_LIMIT");
                auto entity = r.entity(factor, layers);
                entity["id"] = identifier(geometry.size() + 1);
                geometry.append(entity);
            }
        } else
            while (r.code != 0 || r.value != "ENDSEC") {
                if (section == "HEADER" && r.code == 9 && r.value == "$ACADVER") {
                    r.next();
                    require(r.code == 1, "$ACADVER");
                    version = r.value;
                } else if (section == "HEADER" && r.code == 9 && r.value == "$INSUNITS") {
                    r.next();
                    require(r.code == 70, "$INSUNITS");
                    factor = r.value == "1"   ? 25.4
                             : r.value == "4" ? 1
                             : r.value == "5" ? 10
                             : r.value == "6" ? 1000
                                              : 0;
                }
                r.next();
            }
        r.expect(0, "ENDSEC");
    }
    require(found && r.code == 0 && r.value == "EOF" && r.input.trimmed().empty(), "DXF end");
    blank.remove("drafting");
    blank["layers"] = layers;
    blank["geometry"] = geometry;
    return blank;
}
QByteArray writeDxf(const Document &document, int version) {
    require(version == 2000 || version == 2013, "version");
    QByteArray out;
    auto put = [&](int tag, const QByteArray &s) {
        out += QByteArray::number(tag) + "\r\n" + s + "\r\n";
    };
    auto number = [&](int tag, double x) { put(tag, QByteArray::number(x, 'g', 17)); };
    auto pair = [&](int k, Point p) {
        number(k, p.x);
        number(k + 10, p.y);
    };
    put(0, "SECTION");
    put(2, "HEADER");
    put(9, "$ACADVER");
    put(1, version == 2000 ? "AC1015" : "AC1027");
    put(9, "$INSUNITS");
    number(70, 4);
    put(0, "ENDSEC");
    put(0, "SECTION");
    put(2, "ENTITIES");
    require(document.drafting().network == sketch::Network{}, "network", "LOSSY_EXPORT");
    require(document.drafting().sheets.empty(), "layouts", "LOSSY_EXPORT");
    require(document.drafting().groups.empty() && document.drafting().cameras.empty(),
            "groups or views", "LOSSY_EXPORT");
    require(document.drafting().presets.empty(), "styles", "LOSSY_EXPORT");
    require(document.drafting().blocks.empty(), "blocks", "LOSSY_EXPORT");
    require(!document.entities().empty(), "geometry");
    for (auto &[name, layer] : document.layers()) {
        require(layer == Layer{} &&
                    std::all_of(name.begin(), name.end(),
                                [](unsigned char c) {
                                    return c >= 32 && c < 127 &&
                                           !QByteArray("<>/\\\":;?*|,=`").contains(c);
                                }),
                QString::fromStdString(name), "LOSSY_EXPORT");
    }
    for (auto &e : document.entities()) {
        require(e.drivers.empty(), identifier(e.id), "LOSSY_EXPORT");
        auto begin = [&](QByteArray name, QByteArray subclass) {
            put(0, name);
            put(5, QByteArray::number(e.id + 256, 16).toUpper());
            put(100, "AcDbEntity");
            put(8, QByteArray::fromStdString(e.layer));
            put(100, subclass);
        };
        if (auto line = std::get_if<Line>(&e.shape)) {
            begin("LINE", "AcDbLine");
            pair(10, line->start);
            pair(11, line->end);
        } else if (auto p = std::get_if<Node>(&e.shape)) {
            begin("POINT", "AcDbPoint");
            pair(10, p->position);
        } else if (auto circle = std::get_if<Circle>(&e.shape)) {
            begin("CIRCLE", "AcDbCircle");
            pair(10, circle->center);
            number(40, circle->radius);
        } else if (auto arc = std::get_if<Arc>(&e.shape)) {
            begin("ARC", "AcDbCircle");
            pair(10, arc->center);
            number(40, arc->radius);
            put(100, "AcDbArc");
            number(50, positiveAngle(arc->startAngle) * 360 / fullTurn);
            number(51, positiveAngle(arc->startAngle + arc->sweep) * 360 / fullTurn);
        } else if (auto ellipse = std::get_if<Ellipse>(&e.shape)) {
            begin("ELLIPSE", "AcDbEllipse");
            pair(10, ellipse->center);
            auto swap = ellipse->ry > ellipse->rx;
            auto t = ellipse->angle + (swap ? fullTurn / 4 : 0);
            double major = std::max(ellipse->rx, ellipse->ry);
            pair(11, Point{cos(t), sin(t)} * major);
            number(40, std::min(ellipse->rx, ellipse->ry) / major);
            auto start = ellipse->complete()
                             ? 0
                             : positiveAngle(ellipse->startAngle - (swap ? fullTurn / 4 : 0));
            number(41, start);
            number(42, ellipse->complete() ? fullTurn : positiveAngle(start + ellipse->sweep));
        } else {
            Polyline poly;
            if (auto p = std::get_if<Polyline>(&e.shape))
                poly = *p;
            else if (auto rect = std::get_if<Rectangle>(&e.shape)) {
                poly.vertices = {rect->low,
                                 {rect->high.x, rect->low.y},
                                 rect->high,
                                 {rect->low.x, rect->high.y}};
                poly.closed = true;
            } else
                throw Failure{"LOSSY_EXPORT", identifier(e.id)};
            begin("LWPOLYLINE", "AcDbPolyline");
            number(90, poly.vertices.size());
            number(70, poly.closed);
            for (size_t i = 0; i < poly.vertices.size(); ++i) {
                pair(10, poly.vertices[i]);
                if (i < poly.count() && poly.bulge(i))
                    number(42, poly.bulge(i));
            }
        }
        require(out.size() <= 32 * 1024 * 1024, "DXF", "RESOURCE_LIMIT");
    }
    put(0, "ENDSEC");
    put(0, "EOF");
    return out;
}
} // namespace cad
