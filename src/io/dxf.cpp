#include "dxf.h"
#include <QMap>
#include <QSet>
namespace cad {
namespace {
const QStringList palette{"",        "#ff0000", "#ffff00", "#00ff00", "#00ffff",
                          "#0000ff", "#ff00ff", "#e6f3ff", "#808080", "#c0c0c0"};
const QMap<QByteArray, QList<double>> patterns{{"continuous", {}},
                                               {"dashed", {12, -6}},
                                               {"hidden", {6, -3}},
                                               {"center", {30, -5, 5, -5}},
                                               {"phantom", {30, -5, 5, -5, 5, -5}},
                                               {"dotted", {0, -3}}};
bool supportedRecord(QByteArrayView type) {
    return type == "RAY" || type == "XLINE" || type == "LINE" || type == "POINT" ||
           type == "CIRCLE" || type == "ARC" || type == "LWPOLYLINE" || type == "ELLIPSE" ||
           type == "POLYLINE" || type == "SPLINE" || type == "TEXT" || type == "MTEXT" ||
           type == "INSERT";
}
struct Reader {
    QByteArrayView input;
    int code = -1;
    QByteArrayView value;
    QByteArrayView line(bool literal = false) {
        auto i = input.indexOf('\n');
        if (i == -1)
            i = input.size();
        require(i <= 4096, "DXF line", "RESOURCE_LIMIT");
        auto s = input.first(i);
        if (s.endsWith(char(13)))
            s = s.first(s.size() - 1);
        if (!literal)
            s = s.trimmed();
        input = input.sliced(std::min(input.size(), i + 1));
        return s;
    }
    void next() {
        bool ok = false;
        code = line().toInt(&ok);
        require(ok && code >= 0 && code <= 1071 && !input.empty(), "DXF group");
        value = line(code == 1 || code == 3);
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
    void layerTable(Obj &layers) {
        QSet<QString> seen;
        while (code != 0 || value != "ENDSEC") {
            if (code != 0 || value != "LAYER") {
                next();
                continue;
            }
            next();
            QMap<int, QByteArray> tags;
            while (code) {
                if (code == 2 || code == 6 || code == 62 || code == 70 || code == 290 ||
                    code == 370 || code == 420) {
                    require(!tags.contains(code), "DXF layer property");
                    tags.insert(code, value.toByteArray());
                }
                next();
            }
            auto name = QString::fromLatin1(tags.value(2));
            checkLayer(name);
            require(!seen.contains(name.toUpper()) && seen.size() < 128, "DXF layer");
            seen.insert(name.toUpper());
            auto integer = [&](int key, int fallback) {
                if (!tags.contains(key))
                    return fallback;
                bool ok = false;
                int n = tags.value(key).toInt(&ok);
                require(ok, "DXF layer number");
                return n;
            };
            Layer state;
            auto flags = integer(70, 0), color = integer(62, 7), plot = integer(290, 1);
            require(flags >= 0 && !(flags & ~71) && color && color >= -255 && color <= 255 &&
                        (plot == 0 || plot == 1),
                    "DXF layer flags", "UNSUPPORTED_ENTITY");
            state.visible = color > 0;
            state.frozen = flags & 1;
            state.locked = flags & 4;
            state.printable = plot;
            int weight = integer(370, -3);
            require(weight == -3 || (weight > 0 && weight <= 211), "DXF layer weight",
                    "UNSUPPORTED_ENTITY");
            if (weight > 0)
                state.lineweight = weight / 100.;
            auto pattern = tags.value(6, "continuous").toLower();
            require(patterns.contains(pattern), "DXF linetype", "UNSUPPORTED_ENTITY");
            state.pattern = pattern.toStdString();
            if (tags.contains(420)) {
                auto rgb = integer(420, 0);
                require(rgb >= 0 && rgb <= 0xffffff, "DXF RGB");
                state.color = QString("#%1").arg(rgb, 6, 16, QChar('0')).toStdString();
            } else {
                require(std::abs(color) < palette.size(), "DXF indexed color",
                        "UNSUPPORTED_ENTITY");
                state.color = palette.at(std::abs(color)).toStdString();
            }
            layers[name] = layerData({{name.toStdString(), state}}).value(name);
        }
    }
    Obj attribute(double factor, const QString &layer) {
        const bool definition = value == "ATTDEF";
        next();
        QMap<int, double> tags;
        QString tag, content;
        while (code != 0) {
            if (code == 1 || code == 2) {
                auto &text = code == 1 ? content : tag;
                require(text.isEmpty() && value.isValidUtf8() && value.size() <= 255,
                        "DXF attribute text");
                text = QString::fromUtf8(value);
                require(!text.contains("%%") && !text.contains("%<") && !text.contains(QChar(92)),
                        "DXF attribute formatting", "UNSUPPORTED_ENTITY");
            } else if (code == 8) {
                require(value == "0" || QString::fromLatin1(value) == layer, "DXF attribute layer",
                        "UNSUPPORTED_ENTITY");
            } else if (code == 7) {
                require(value.toByteArray().toUpper() == "STANDARD", "DXF attribute font",
                        "UNSUPPORTED_ENTITY");
            } else if (code == 10 || code == 20 || code == 40 || code == 50) {
                require(!tags.contains(code), "DXF attribute property");
                tags[code] = number(value);
            } else if (code == 30 || code == 31 || code == 39 || code == 41 || code == 51 ||
                       code == 60 || code == 67 || code == 70 || code == 71 || code == 72 ||
                       code == 74 || code == 210 || code == 220 || code == 230) {
                require(number(value) == (code == 230 || code == 41 ? 1 : 0),
                        "DXF attribute orientation, flags or visibility", "UNSUPPORTED_ENTITY");
            } else if (code == 101 || code == 280) {
                require(code == 280 && number(value) == 0, "DXF extended attribute",
                        "UNSUPPORTED_ENTITY");
            }
            next();
        }
        checkLayer(tag);
        require(!tag.contains(' ') && tags.contains(10) && tags.contains(20) &&
                    tags.value(40) > 0 && (!definition || !content.isEmpty()),
                "DXF attribute");
        return {{"tag", tag},
                {"value", content},
                {"position", Arr{tags[10] * factor, tags[20] * factor}},
                {"height", tags[40] * factor},
                {"rotation", tags.value(50) * fullTurn / 360}};
    }
    static QByteArray handle(QByteArrayView text) {
        require(!text.empty() && text.size() <= 16 &&
                    std::all_of(text.begin(), text.end(),
                                [](unsigned char c) {
                                    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') ||
                                           (c >= 'a' && c <= 'f');
                                }),
                "DXF handle");
        bool ok = false;
        auto number = text.toULongLong(&ok, 16);
        require(ok && number, "DXF handle");
        return QByteArray::number(number, 16);
    }
    struct Leader {
        QByteArray target;
        QString layer = "0";
        Point tip{}, end{};
    };
    Leader leader(double factor) {
        next();
        Leader data;
        int vertices = 0;
        QSet<int> seen;
        while (code) {
            if (code == 10) {
                require(vertices < 2, "DXF leader path", "UNSUPPORTED_ENTITY");
                double x = number(value);
                next();
                require(code == 20, "DXF leader Y");
                (vertices++ ? data.end : data.tip) = Point{x * factor, number(value) * factor};
            } else if (code == 8 || code == 340 || code == 76 || code == 3) {
                require(!seen.contains(code), "DXF duplicate leader group");
                seen.insert(code);
                if (code == 340)
                    data.target = handle(value);
                if (code == 8)
                    data.layer = QString::fromLatin1(value);
                if (code == 76)
                    require(number(value) == 2, "DXF leader vertices", "UNSUPPORTED_ENTITY");
                if (code == 3)
                    require(value.trimmed().compare("Standard", Qt::CaseInsensitive) == 0,
                            "DXF leader style", "UNSUPPORTED_ENTITY");
            } else if (code == 30 || code == 71 || code == 72 || code == 73 || code == 75 ||
                       code == 67 || code == 60 || code == 210 || code == 220 || code == 230 ||
                       (code >= 212 && code <= 213) || (code >= 222 && code <= 223) ||
                       (code >= 232 && code <= 233))
                require(number(value) == (code == 71 || code == 230 ? 1 : 0),
                        "DXF leader style or plane", "UNSUPPORTED_ENTITY");
            else if (code == 1001 || code == 20 || code == 77)
                throw Failure{"UNSUPPORTED_ENTITY", "DXF leader overrides"};
            next();
        }
        require(!data.target.isEmpty() && vertices == 2 && (data.end - data.tip).norm() > 1e-9,
                "DXF leader requires two points and attached MTEXT", "UNSUPPORTED_ENTITY");
        return data;
    }
    Obj entity(double factor, Obj &layers, QByteArray *textHandle = nullptr) {
        auto type = value;
        require(supportedRecord(type), "DXF entity type", "UNSUPPORTED_ENTITY");
        next();
        QMap<int, double> tags;
        QString layer = "0";
        Arr vertices, bulges, weights, knots;
        QString label;
        auto spline = type == "SPLINE";
        const bool multi = type == "MTEXT";
        bool finalText = false;
        while (code != 0) {
            if (multi && textHandle && code == 5) {
                require(textHandle->isEmpty(), "DXF duplicate text handle");
                *textHandle = handle(value);
            } else if (multi && (code == 1 || code == 3)) {
                require(!finalText && value.isValidUtf8() && label.size() + value.size() <= 4096,
                        "DXF MTEXT");
                label += QString::fromUtf8(value);
                finalText = code == 1;
            } else if (multi && (code == 43 || code == 42)) {
                require(number(value) >= 0, "DXF MTEXT extent");
            } else if (multi && (code == 44 || code == 75 || code == 90)) {
                require(number(value) == (code == 44 ? 1 : 0), "DXF MTEXT columns, spacing or mask",
                        "UNSUPPORTED_ENTITY");
            } else if ((type == "TEXT" && code == 1) || (type == "INSERT" && code == 2)) {
                require(label.isEmpty() && value.isValidUtf8(), "DXF text");
                label = QString::fromUtf8(value);
                require(!label.contains("%%") && !label.contains(QChar(92)), "DXF escapes",
                        "UNSUPPORTED_ENTITY");
            } else if (spline && (code == 40 || code == 41)) {
                auto &list = code == 40 ? knots : weights;
                require(list.size() < 136, "spline", "RESOURCE_LIMIT");
                list.append(number(value));
            } else if (code == 8) {
                layer = QString::fromLatin1(value);
                checkLayer(layer);
                require(value.isValidUtf8() && layer.toUtf8() == value, "DXF layer encoding");
            } else if (type == "INSERT" && code == 43) {
                // Z scale does not move a planar, zero-elevation definition.
                require(number(value) > 0, "DXF insert Z scale", "UNSUPPORTED_ENTITY");
            } else if (code == 67 || code == 30 || code == 31 || code == 38 || code == 39 ||
                       code == 210 || code == 220 || code == 230 || code == 43 || code == 60 ||
                       ((type == "LWPOLYLINE" || type == "POLYLINE") &&
                        (code == 40 || code == 41))) {
                require(number(value) == (code == 230 ? 1 : 0), "DXF plane, width or visibility",
                        "UNSUPPORTED_ENTITY");
            } else if ((type == "LWPOLYLINE" || spline) &&
                       (code == 10 || code == 20 || (!spline && code == 42))) {
                if (code == 10) {
                    require(vertices.size() < (spline ? 128 : 4096) &&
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
                       code == 90 || code == 66 || code == 71 || code == 72 || code == 73 ||
                       code == 74) {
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
        if (type == "POLYLINE") {
            while (code == 0 && value == "VERTEX") {
                next();
                QMap<int, double> point;
                while (code != 0) {
                    if (code == 10 || code == 20 || code == 42) {
                        require(!point.contains(code), "DXF vertex");
                        point[code] = number(value);
                    } else if (code == 30 || code == 40 || code == 41 || code == 70 || code == 39 ||
                               code == 50 || code == 210 || code == 220 || code == 230)
                        require(number(value) == (code == 230 ? 1 : 0),
                                "non-planar or fitted vertex", "UNSUPPORTED_ENTITY");
                    next();
                }
                require(vertices.size() < 4096 && point.contains(10) && point.contains(20),
                        "DXF vertex");
                vertices.append(Arr{point[10] * factor, point[20] * factor});
                bulges.append(point.value(42));
            }
            expect(0, "SEQEND");
            while (code != 0)
                next();
            tags[90] = vertices.size();
        }
        if (type == "INSERT") {
            auto scale = tags.value(41, 1);
            require(scale > 0 && tags.value(42, 1) == scale &&
                        (tags.value(66) == 0 || tags.value(66) == 1) && tags.value(70, 1) == 1 &&
                        tags.value(71, 1) == 1,
                    "insert array, attributes or scale", "UNSUPPORTED_ENTITY");
            item["type"] = "block";
            item["name"] = label;
            item["position"] = xy(xyAt(10));
            item["angle"] = tags.value(50) * fullTurn / 360;
            item["scale"] = scale;
            if (tags.value(66) == 1) {
                Arr attached;
                while (code == 0 && value == "ATTRIB") {
                    require(attached.size() < 32, "DXF attributes", "RESOURCE_LIMIT");
                    attached.append(attribute(factor, layer));
                }
                require(!attached.isEmpty(), "DXF ATTRIB");
                expect(0, "SEQEND");
                while (code != 0)
                    next();
                item["attached"] = attached;
            }
        } else if (multi) {
            label.replace("\\P", "\n");
            require(finalText && !label.contains("%%") && !label.contains("\\") &&
                        !label.contains('{') && !label.contains('}') && !label.contains("%<") &&
                        tags.value(41) == 0 && tags.value(71, 1) == 1 && tags.value(72, 1) == 1 &&
                        tags.value(73, 1) == 1,
                    "plain top-left MTEXT without wrapping", "UNSUPPORTED_ENTITY");
            double angle = tags.value(50) * fullTurn / 360;
            if (tags.contains(11) || tags.contains(21)) {
                Point v{get(11), get(21)};
                require(v.norm() > 1e-12 && !tags.contains(50), "DXF MTEXT direction");
                angle = std::atan2(v.y, v.x);
            }
            double h = get(40) * factor;
            item["type"] = "text";
            item["text"] = label;
            item["height"] = h;
            item["position"] = xy(xyAt(10) + rotated({0, -h}, angle));
            item["style"] = Obj{{"rotation", angle}};
        } else if (type == "TEXT") {
            require(tags.value(41, 1) == 1 && tags.value(51) == 0 && tags.value(71) == 0 &&
                        tags.value(72) == 0 && tags.value(73) == 0,
                    "text alignment or distortion", "UNSUPPORTED_ENTITY");
            item["type"] = "text";
            item["text"] = label;
            item["height"] = get(40) * factor;
            item["position"] = xy(xyAt(10));
            item["style"] = Obj{{"rotation", tags.value(50) * fullTurn / 360}};
        } else if (spline) {
            auto flags = tags.value(70);
            require((flags == 0 || flags == 4 || flags == 8 || flags == 12) &&
                        tags.value(74) == 0 && get(72) == knots.size() &&
                        get(73) == vertices.size() && !vertices.empty() &&
                        vertices.last().toArray().size() == 2,
                    "spline flags or count", "UNSUPPORTED_ENTITY");
            if (weights.empty())
                for (qsizetype i = 0; i < vertices.size(); i++)
                    weights.append(1);
            require(weights.size() == vertices.size(), "weights");
            item["type"] = "spline";
            item["degree"] = get(71);
            item["controls"] = vertices;
            item["weights"] = weights;
            item["knots"] = knots;
        } else if (type == "LWPOLYLINE" || type == "POLYLINE") {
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
        } else if (type == "XLINE" || type == "RAY") {
            auto origin = xyAt(10);
            Point axis{get(11), get(21)};
            require(std::isfinite(axis.norm()) && axis.norm() > 1e-12, "DXF direction");
            item["type"] = type == "RAY" ? "ray" : "xline";
            item["start"] = xy(origin);
            item["end"] = xy(origin + axis * (1 / axis.norm()));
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
// After a rejected import, report unsupported record kinds without interpreting
// their contents. Only fixed names and short hexadecimal handles leave the reader.
Obj dxfUnsupported(const QByteArray &source) {
    Reader r{source, -1, {}};
    Obj counts;
    Arr samples;
    int total = 0;
    try {
        r.next();
        while (r.code == 0 && r.value == "SECTION") {
            r.next();
            require(r.code == 2, "DXF section");
            auto section = r.value;
            r.next();
            while (r.code || r.value != "ENDSEC") {
                if (r.code || (section != "ENTITIES" && section != "BLOCKS") ||
                    supportedRecord(r.value) || r.value == "ATTDEF" || r.value == "ATTRIB" ||
                    r.value == "VERTEX" || r.value == "SEQEND" || r.value == "BLOCK" ||
                    r.value == "ENDBLK") {
                    r.next();
                    continue;
                }
                if (section == "ENTITIES" && r.value == "LEADER") {
                    auto candidate = r;
                    try {
                        candidate.leader(1);
                        r = candidate;
                        continue;
                    } catch (const Failure &) {
                        // Report the original record below, including its source handle.
                    }
                }
                QByteArrayView type = "OTHER";
                for (QByteArrayView name :
                     {"DIMENSION", "LEADER", "MULTILEADER", "HATCH", "ATTRIB", "ATTDEF", "SOLID",
                      "TRACE", "3DFACE", "3DSOLID", "VIEWPORT", "IMAGE", "WIPEOUT", "REGION",
                      "MESH", "ACAD_PROXY_ENTITY"})
                    if (r.value == name)
                        type = name;
                QString key = QString::fromLatin1(type);
                counts[key] = counts.value(key).toInt() + 1;
                ++total;
                Obj example{{"record", key}, {"section", QString::fromLatin1(section)}};
                r.next();
                while (r.code) {
                    if (r.code == 5 && !r.value.empty() && r.value.size() <= 16 &&
                        std::all_of(r.value.begin(), r.value.end(), [](unsigned char c) {
                            return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') ||
                                   (c >= 'a' && c <= 'f');
                        }))
                        example["handle"] = QString::fromLatin1(r.value).toUpper();
                    r.next();
                }
                if (samples.size() < 8)
                    samples.append(example);
            }
            r.next();
        }
        if (r.code || r.value != "EOF" || !r.input.trimmed().empty())
            return {};
    } catch (Failure) {
        return {};
    }
    if (!total)
        return {};
    return {
        {"unsupportedRecords", total}, {"counts", counts}, {"examples", samples}, {"imported", 0}};
}
Obj parseDxf(const QByteArray &source, Obj blank, const QString &inputUnits) {
    Reader r{source, -1, {}};
    r.next();
    QByteArrayView version;
    double factor = 0;
    if (!inputUnits.isEmpty()) {
        factor = QMap<QString, double>{{"in", 25.4}, {"mm", 1}, {"cm", 10}, {"m", 1000}}.value(
            inputUnits);
        require(factor > 0, "--input-units");
    }
    bool declared = false;
    Obj blocks;
    Arr geometry;
    Obj layers = blank["layers"].toObject();
    bool found = false;
    while (r.code == 0 && r.value == "SECTION") {
        r.next();
        require(r.code == 2, "DXF section");
        auto section = r.value;
        r.next();
        if (section == "TABLES") {
            require(!found, "DXF table order");
            r.layerTable(layers);
        } else if (section == "BLOCKS") {
            require(!found && blocks.empty(), "DXF BLOCKS");
            require(factor > 0, "$INSUNITS", "DXF_UNITS");
            while (r.code == 0 && r.value == "BLOCK") {
                r.next();
                QString name;
                QMap<int, double> base;
                while (r.code != 0) {
                    if (r.code == 2) {
                        require(name.isEmpty(), "block name");
                        name = QString::fromLatin1(r.value);
                    }
                    if (r.code == 70 || r.code == 30)
                        require(Reader::number(r.value) == 0 ||
                                    (r.code == 70 && Reader::number(r.value) == 2),
                                "external or non-planar block", "UNSUPPORTED_ENTITY");
                    if (r.code == 10 || r.code == 20) {
                        require(!base.contains(r.code), "base");
                        base[r.code] = Reader::number(r.value) * factor;
                    }
                    r.next();
                }
                const auto key = name.toUpper();
                bool space = key == "*MODEL_SPACE" || key == "*PAPER_SPACE" ||
                             key == "$MODEL_SPACE" || key == "$PAPER_SPACE";
                Arr parts, attributes;
                while (r.code == 0 && r.value != "ENDBLK") {
                    require(!space && parts.size() < 256, "block content", "UNSUPPORTED_ENTITY");
                    if (r.value == "ATTDEF") {
                        require(attributes.size() < 32, "DXF ATTDEF", "RESOURCE_LIMIT");
                        attributes.append(r.attribute(factor, "0"));
                        continue;
                    }
                    auto part = r.entity(factor, layers);
                    require(part.take("layer") == "0", "block layer", "UNSUPPORTED_ENTITY");
                    parts.append(part);
                }
                r.expect(0, "ENDBLK");
                while (r.code != 0)
                    r.next();
                if (!space) {
                    checkLayer(name);
                    require(base.size() == 2 && !blocks.contains(name) && blocks.size() < 128,
                            "block definition");
                    Obj def{{"base", Arr{base[10], base[20]}}, {"members", parts}};
                    if (!attributes.empty())
                        def["attributes"] = attributes;
                    blocks[name] = def;
                }
            }
        } else if (section == "ENTITIES") {
            require(!found && (version == "AC1015" || version == "AC1027" || version == "AC1009"),
                    "DXF version", "UNSUPPORTED_VERSION");
            require(factor > 0, "$INSUNITS", "DXF_UNITS");
            found = true;
            QMap<QByteArray, int> labels;
            std::vector<Reader::Leader> arrows;
            while (r.code == 0 && r.value != "ENDSEC") {
                require(geometry.size() + qsizetype(arrows.size()) < 100000, "geometry",
                        "RESOURCE_LIMIT");
                if (r.value == "LEADER" && version != "AC1009") {
                    arrows.push_back(r.leader(factor));
                    continue;
                }
                QByteArray handle;
                auto entity = r.entity(factor, layers, &handle);
                if (!handle.isEmpty()) {
                    require(!labels.contains(handle), "DXF duplicate MTEXT handle");
                    labels[handle] = int(geometry.size());
                }
                entity["id"] = identifier(geometry.size() + 1);
                geometry.append(entity);
            }
            for (auto &arrow : arrows) {
                int index = labels.value(arrow.target, -1);
                require(index >= 0, "DXF leader target", "UNSUPPORTED_ENTITY");
                auto label = geometry[index].toObject();
                require(label["layer"] == arrow.layer &&
                            (arrow.end - point(label["position"])).norm() <= tolerance(arrow.end),
                        "DXF leader attachment", "UNSUPPORTED_ENTITY");
                Arr tips = label.value("tips").toArray();
                require(tips.size() < 16, "DXF leader count", "RESOURCE_LIMIT");
                tips.append(xy(arrow.tip));
                label["tips"] = tips;
                label["symbol"] = "none";
                label["type"] = "leader";
                geometry[index] = label;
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
                    require(!declared, "duplicate $INSUNITS");
                    declared = true;
                    if (r.value != "0") {
                        require(inputUnits.isEmpty(),
                                "--input-units applies only to unitless files");
                        factor = r.value == "1"   ? 25.4
                                 : r.value == "4" ? 1
                                 : r.value == "5" ? 10
                                 : r.value == "6" ? 1000
                                                  : 0;
                        require(factor > 0, "$INSUNITS", "UNSUPPORTED_ENTITY");
                    }
                }
                r.next();
            }
        r.expect(0, "ENDSEC");
    }
    require(found && r.code == 0 && r.value == "EOF" && r.input.trimmed().empty(), "DXF end");
    // INSERT holds world-space text while ATTDEF is in the block's local
    // coordinates. A moved or restyled instance cannot be expressed as a
    // value override. Reject it before publishing any part of the drawing.
    auto resolve = [&](Arr items) {
        for (qsizetype i = 0; i < items.size(); ++i) {
            auto item = items[i].toObject();
            if (item["type"] != "block")
                continue;
            auto def = blocks.value(item["name"].toString()).toObject();
            auto fields = def.value("attributes").toArray();
            auto actual = item.take("attached").toArray();
            require(actual.size() == fields.size(), "DXF attribute count", "UNSUPPORTED_ENTITY");
            if (fields.empty())
                continue;
            Arr values;
            QSet<QString> seen;
            auto scale = item["scale"].toDouble(), angle = item["angle"].toDouble();
            for (auto row : actual) {
                auto attr = row.toObject();
                auto key = attr["tag"].toString();
                auto match = std::find_if(fields.constBegin(), fields.constEnd(),
                                          [&](Value v) { return v.toObject()["tag"] == key; });
                require(match != fields.constEnd() && !seen.contains(key), "DXF attribute tag");
                seen.insert(key);
                auto spec = (*match).toObject();
                auto pos = point(item["position"]) +
                           rotated((point(spec["position"]) - point(def["base"])) * scale, angle);
                auto rot = spec["rotation"].toDouble() + angle - attr["rotation"].toDouble();
                require((pos - point(attr["position"])).norm() <= tolerance(pos) &&
                            std::abs(spec["height"].toDouble() * scale -
                                     attr["height"].toDouble()) < 1e-7 &&
                            std::abs(std::remainder(rot, fullTurn)) < 1e-9,
                        "DXF moved or restyled attribute", "UNSUPPORTED_ENTITY");
                if (attr["value"] != spec["value"])
                    values.append(Obj{{"tag", key}, {"value", attr["value"]}});
            }
            if (!values.empty())
                item["attributes"] = values;
            items[i] = item;
        }
        return items;
    };
    for (auto name : blocks.keys()) {
        auto def = blocks[name].toObject();
        def["members"] = resolve(def["members"].toArray());
        blocks[name] = def;
    }
    geometry = resolve(geometry);
    blank.remove("drafting");
    blank["blocks"] = blocks;
    blank["layers"] = layers;
    blank["geometry"] = geometry;
    return blank;
}
QByteArray writeDxf(const Document &document, int version, Obj *losses) {
    // Preflight and export evaluate the same predicates. In preflight retain
    // counts and a bounded sample, then reject the entire stream on any loss.
    QString first;
    Obj counts;
    Arr examples;
    auto check = [&](bool ok, QString field, QString reason) {
        if (ok)
            return;
        if (!losses)
            throw Failure{"LOSSY_EXPORT", field};
        if (first.isEmpty())
            first = field;
        counts[reason] = counts.value(reason).toInt() + 1;
        if (examples.size() < 8)
            examples.append(Obj{{"field", field}, {"reason", reason}});
    };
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

    auto &settings = document.drafting();
    check(settings.network == sketch::Network{}, "network", "constraintNetwork");
    check(settings.sheets.empty(), "layouts", "paperSpace");
    check(settings.groups.empty(), "groups", "groups");
    check(settings.cameras.empty(), "views", "namedViews");
    check(settings.presets.empty(), "styles", "annotationPresets");
    check(settings.frames.empty(), "frames", "coordinateSystems");
    check(settings.isolate.empty(), "isolate", "layerIsolation");
    require(!document.entities().empty(), "geometry");
    for (auto &[name, layer] : document.layers()) {
        check(layer.opacity == 1, QString::fromStdString(name), "layerOpacity");
        check(patterns.contains(QByteArray::fromStdString(layer.pattern)),
              QString::fromStdString(name), "layerPattern");
        check(std::all_of(name.begin(), name.end(),
                          [](unsigned char c) {
                              return c >= 32 && c < 127 &&
                                     !QByteArray("<>/\\\":;?*|,=`").contains(c);
                          }),
              QString::fromStdString(name), "layerName");
    }
    int handle = 256;
    auto record = [&](QByteArray type, QByteArray subclass, int owner) {
        put(0, type);
        put(5, QByteArray::number(handle++, 16).toUpper());
        if (owner)
            put(330, QByteArray::number(owner, 16).toUpper());
        put(100, "AcDbSymbolTableRecord");
        put(100, subclass);
    };
    auto table = [&](QByteArray type, int count) {
        put(0, "TABLE");
        put(2, type);
        put(5, QByteArray::number(handle, 16).toUpper());
        put(100, "AcDbSymbolTable");
        number(70, count);
        return handle++;
    };
    put(0, "SECTION");
    put(2, "TABLES");
    int lineTable = table("LTYPE", int(patterns.size()));
    for (auto it = patterns.begin(); it != patterns.end(); ++it) {
        record("LTYPE", "AcDbLinetypeTableRecord", lineTable);
        put(2, it.key().toUpper());
        number(70, 0);
        put(3, it.key());
        number(72, 65);
        number(73, it.value().size());
        double period = 0;
        for (double d : it.value())
            period += std::abs(d);
        number(40, period);
        for (double d : it.value()) {
            number(49, d);
            number(74, 0);
        }
    }
    put(0, "ENDTAB");
    int layerTable = table("LAYER", int(document.layers().size()));
    QSet<QString> seen;
    for (auto &[name, l] : document.layers()) {
        auto key = QString::fromStdString(name).toUpper();
        check(!seen.contains(key), QString::fromStdString(name), "duplicateLayerName");
        seen.insert(key);
        auto color = QString::fromStdString(l.color).toLower();
        auto aci = palette.indexOf(color);
        check(aci > 0 || version == 2013, QString::fromStdString(name), "requiresTrueColor2013");
        auto weight = qRound(l.lineweight * 100);
        static const QList<int> weights{5,  9,  13, 15, 18,  20,  25,  30,  35,  40,  50, 53,
                                        60, 70, 80, 90, 100, 106, 120, 140, 158, 200, 211};
        check(weights.contains(weight) && std::abs(l.lineweight * 100 - weight) < 1e-9,
              QString::fromStdString(name), "lineweight");
        record("LAYER", "AcDbLayerTableRecord", layerTable);
        put(2, QByteArray::fromStdString(name));
        number(70, (l.frozen ? 1 : 0) | (l.locked ? 4 : 0));
        number(62, (l.visible ? 1 : -1) * (aci > 0 ? aci : 7));
        if (aci < 0)
            number(420, color.mid(1).toInt(nullptr, 16));
        put(6, QByteArray::fromStdString(l.pattern).toUpper());
        number(290, l.printable ? 1 : 0);
        number(370, weight);
    }
    put(0, "ENDTAB");
    put(0, "ENDSEC");
    auto writeAttribute = [&](const std::string &tag, const Annotation &a, bool definition) {
        auto key = QByteArray::fromStdString(tag), text = QByteArray::fromStdString(a.text);
        auto valid = [&](const QByteArray &data) {
            return !data.isEmpty() && data.size() <= 255 && !data.contains("%%") &&
                   !data.contains("%<") && !data.contains(char(92)) &&
                   std::all_of(data.begin(), data.end(), [&](unsigned char c) {
                       return c >= 32 && (version == 2013 || c < 127);
                   });
        };
        check(valid(key) && !key.contains(' ') && valid(text), QString::fromStdString(tag),
              "attributeText");
        pair(10, a.position);
        number(40, a.height);
        put(1, text);
        number(50, a.rotation * 360 / fullTurn);
        put(100, definition ? "AcDbAttributeDefinition" : "AcDbAttribute");
        if (definition)
            put(3, key);
        put(2, key);
        number(70, 0);
    };
    auto writeEntity = [&](const Entity &e) {
        check(e.drivers.empty(), identifier(e.id), "drivingDimensions");
        auto begin = [&](QByteArray name, QByteArray subclass) {
            put(0, name);
            put(5, QByteArray::number(handle++, 16).toUpper());
            put(100, "AcDbEntity");
            put(8, QByteArray::fromStdString(e.layer));
            put(100, subclass);
        };
        if (auto c = std::get_if<Construction>(&e.shape)) {
            begin(c->ray ? "RAY" : "XLINE", c->ray ? "AcDbRay" : "AcDbXline");
            auto direction = c->end - c->start;
            pair(10, c->start);
            pair(11, direction * (1 / direction.norm()));
        } else if (auto s = std::get_if<Spline>(&e.shape)) {
            begin("SPLINE", "AcDbSpline");
            number(70, 12);
            number(71, s->degree);
            number(72, s->knots.size());
            number(73, s->controls.size());
            number(74, 0);
            number(210, 0);
            number(220, 0);
            number(230, 1);
            for (auto k : s->knots)
                number(40, k);
            for (auto w : s->weights)
                number(41, w);
            for (auto p : s->controls) {
                pair(10, p);
                number(30, 0);
            }
        } else if (auto b = std::get_if<Block>(&e.shape)) {
            const auto &def = *document.drafting().blocks.at(b->name);
            int owner = handle;
            begin("INSERT", "AcDbBlockReference");
            if (!def.attributes.empty())
                number(66, 1);
            put(2, QByteArray::fromStdString(b->name));
            pair(10, b->position);
            number(41, b->scale);
            number(42, b->scale);
            number(50, b->angle * 360 / fullTurn);
            if (!def.attributes.empty()) {
                auto child = [&](QByteArray type) {
                    put(0, type);
                    put(5, QByteArray::number(handle++, 16).toUpper());
                    put(330, QByteArray::number(owner, 16).toUpper());
                    put(100, "AcDbEntity");
                    put(8, QByteArray::fromStdString(e.layer));
                };
                for (auto &[tag, field] : def.attributes) {
                    auto attr = field;
                    attr.position =
                        b->position + rotated((attr.position - def.base) * b->scale, b->angle);
                    attr.height *= b->scale;
                    attr.rotation = positiveAngle(attr.rotation + b->angle);
                    if (b->attributes.contains(tag))
                        attr.text = b->attributes.at(tag);
                    child("ATTRIB");
                    put(100, "AcDbText");
                    writeAttribute(tag, attr, false);
                }
                child("SEQEND");
            }
        } else if (auto a = std::get_if<Annotation>(&e.shape); a && a->literal()) {
            auto data = annotationData(*a);
            auto style = data["style"].toObject();
            style.remove("rotation");
            auto text = QByteArray::fromStdString(a->text);
            bool leader = a->type == "leader";
            bool multi = leader || text.contains('\n');
            if (leader)
                check(a->symbol == "none" && e.id > 0, identifier(e.id), "leaderSymbol");
            check(style.empty(), identifier(e.id), "textStyle");
            check(!text.contains("%%") && !text.contains(char(92)) && !text.contains("%<") &&
                      std::all_of(text.begin(), text.end(),
                                  [&](unsigned char c) {
                                      return (c >= 32 && (c < 127 || version == 2013)) ||
                                             (multi && c == '\n');
                                  }),
                  identifier(e.id), "textEncoding");
            if (multi) {
                check(!text.contains('{') && !text.contains('}'), identifier(e.id),
                      "mtextFormatting");
                text.replace("\n", "\\P");
                int annotation = handle;
                begin("MTEXT", "AcDbMText");
                pair(10, a->position + rotated({0, a->height}, a->rotation));
                number(40, a->height);
                number(41, 0);
                number(71, 1);
                number(72, 1);
                while (text.size() > 250) {
                    int end = 250;
                    while ((text[end] & 0xc0) == 0x80)
                        --end;
                    put(3, text.left(end));
                    text.remove(0, end);
                }
                put(1, text);
                pair(11, rotated({1, 0}, a->rotation));
                if (leader) {
                    for (auto tip : a->tips) {
                        check((tip - a->position).norm() > 1e-9, identifier(e.id), "leaderLength");
                        begin("LEADER", "AcDbLeader");
                        put(3, "Standard");
                        number(71, 1);
                        number(72, 0);
                        number(73, 0);
                        number(75, 0);
                        number(76, 2);
                        pair(10, tip);
                        number(30, 0);
                        pair(10, a->position);
                        number(30, 0);
                        put(340, QByteArray::number(annotation, 16).toUpper());
                    }
                }
            } else {
                check(text.size() <= 255, identifier(e.id), "textLength");
                begin("TEXT", "AcDbText");
                pair(10, a->position);
                number(40, a->height);
                put(1, text);
                number(50, a->rotation * 360 / fullTurn);
                put(100, "AcDbText");
            }
        } else if (auto line = std::get_if<Line>(&e.shape)) {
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
            } else {
                check(false, identifier(e.id), kind(e.shape));
                return;
            }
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
    };
    if (!document.drafting().blocks.empty()) {
        put(0, "SECTION");
        put(2, "BLOCKS");
        QSet<QString> blockNames;
        for (auto &[name, definition] : document.drafting().blocks) {
            auto original = QString::fromStdString(name);
            auto key = original.toUpper();
            check(!blockNames.contains(key), original, "duplicateBlockName");
            blockNames.insert(key);

            auto label = QByteArray::fromStdString(name);
            check(std::all_of(label.begin(), label.end(),
                              [](unsigned char c) {
                                  return c >= 32 && c < 127 &&
                                         !QByteArray("<>/\\\":;?*|,=`").contains(c);
                              }),
                  original, "blockName");
            auto marker = [&](QByteArray tag, QByteArray subclass) {
                put(0, tag);
                put(5, QByteArray::number(handle++, 16).toUpper());
                put(100, "AcDbEntity");
                put(8, "0");
                put(100, subclass);
            };
            marker("BLOCK", "AcDbBlockBegin");
            put(2, label);
            number(70, definition->attributes.empty() ? 0 : 2);
            pair(10, definition->base);
            put(3, label);
            for (auto &member : definition->members)
                writeEntity({0, member});
            QSet<QString> tags;
            for (auto &[tag, field] : definition->attributes) {
                auto key = QString::fromStdString(tag).toUpper();
                check(!tags.contains(key), original, "duplicateAttribute");
                tags.insert(key);
                marker("ATTDEF", "AcDbText");
                writeAttribute(tag, field, true);
            }
            marker("ENDBLK", "AcDbBlockEnd");
        }
        put(0, "ENDSEC");
    }
    put(0, "SECTION");
    put(2, "ENTITIES");
    for (auto &entity : document.entities())
        writeEntity(entity);
    put(0, "ENDSEC");
    put(0, "EOF");
    if (!counts.empty()) {
        *losses = {{"counts", counts}, {"examples", examples}};
        throw Failure{"LOSSY_EXPORT", first};
    }
    return out;
}
} // namespace cad
