#pragma once
#include "registry.h"

namespace cad {
// Original schematic symbols in model millimetres. Every entry can be edited
// with block.define or copied verbatim into an automation transaction.
inline Obj symbols() {
    Obj library;
    auto line = [](double x, double y, double u, double v) {
        return Obj{{"type", "line"}, {"start", Arr{x, y}}, {"end", Arr{u, v}}};
    };
    auto add = [&](QString key, QString name, Arr parts, Arr attributes = {}) {
        Obj args{{"name", name}, {"base", Arr{0, 0}}, {"members", parts}};
        if (!attributes.empty())
            args["attributes"] = attributes;
        library[key] = Obj{{"command", "block.define"}, {"args", args}};
    };
    auto attr = [](QString tag, QString initial, Arr position, double size) {
        return Obj{{"tag", tag},
                   {"value", initial},
                   {"position", position},
                   {"height", size},
                   {"rotation", 0}};
    };
    add("ground", "Earth ground",
        {line(0, 0, 0, -8), line(-5, -8, 5, -8), line(-3, -10, 3, -10), line(-1, -12, 1, -12)});
    add("door", "Door 900",
        {line(0, 0, 0, 900), line(0, 900, 36, 900), line(36, 900, 36, 0), line(36, 0, 0, 0),
         Obj{{"type", "arc"},
             {"center", Arr{0, 0}},
             {"radius", 900},
             {"startAngle", 0},
             {"sweep", 1.5707963267948966}}});
    add("hex", "Hex head 10 AF",
        {Obj{{"type", "polyline"},
             {"closed", true},
             {"bulges", Arr{}},
             {"vertices", Arr{Arr{5.773502691896258, 0}, Arr{2.886751345948129, 5},
                              Arr{-2.886751345948129, 5}, Arr{-5.773502691896258, 0},
                              Arr{-2.886751345948129, -5}, Arr{2.886751345948129, -5}}}},
         Obj{{"type", "circle"}, {"center", Arr{0, 0}}, {"radius", 4.7}}});
    auto box = [](double x, double y, double u, double v) {
        return Obj{{"type", "rectangle"}, {"min", Arr{x, y}}, {"max", Arr{u, v}}};
    };
    // The insertion point is the surface contact, arrow tip or left edge
    // of the frame. Values are instance attributes, not dimension drivers.
    add("finish", "Surface finish",
        {line(-3, 5, 0, 0), line(0, 0, 6, 10), line(6, 10, 24, 10), line(-3, 5, 3, 5)},
        {attr("Roughness", "Ra 1.6", {7, 11}, 3)});
    add("filletWeld", "Fillet weld",
        {line(0, 0, 10, 10), line(0, 0, 1.2, 3), line(0, 0, 3, 1.2), line(10, 10, 44, 10),
         line(22, 10, 22, 4), line(22, 4, 28, 10)},
        {attr("Size", "a4", {14, 5}, 3), attr("Length", "40", {31, 5}, 3)});
    add("datum", "Datum marker",
        {line(-3, 0, 3, 0), line(-3, 0, 0, 4), line(3, 0, 0, 4), line(0, 4, 0, 10),
         box(-5, 10, 5, 20)},
        {attr("Datum", "A", {-1.6, 13}, 4)});
    add("parallelism", "Parallelism frame",
        {box(0, -5, 40, 5), line(10, -5, 10, 5), line(30, -5, 30, 5), line(2, -3, 6, 3),
         line(4, -3, 8, 3)},
        {attr("Tolerance", "0.05", {13, -1.5}, 3), attr("Datum", "A", {33, -1.5}, 3)});
    add("title", "Drawing title",
        {Obj{{"type", "rectangle"}, {"min", Arr{0, 0}}, {"max", Arr{150, 30}}},
         line(0, 12, 150, 12), line(105, 0, 105, 12), line(130, 0, 130, 12)},
        {attr("Title", "Assembly", {4, 18}, 5), attr("Number", "DRG-001", {4, 4}, 3.5),
         attr("Scale", "1:1", {109, 4}, 3.5), attr("Revision", "A", {134, 4}, 3.5)});
    return library;
}
} // namespace cad
