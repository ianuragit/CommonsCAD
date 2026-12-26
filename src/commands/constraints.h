#pragma once
#include "geometry.h"
namespace cad {
inline void checkDrivers(Entity &e, bool apply = false) {
    auto result = sketch::project(e.shape, e.drivers, apply);
    require(result != sketch::Status::unsupported, identifier(e.id), "UNSUPPORTED_ENTITY");
    require(result != sketch::Status::redundant, identifier(e.id), "REDUNDANT_CONSTRAINT");
    require(result == sketch::Status::valid, identifier(e.id), "CONSTRAINT_CONFLICT");
}
inline void setDriver(Entity &e, const Obj &args) {
    auto key = args["kind"].toString().toStdString();
    if (args["action"] == "remove") {
        require(e.drivers.erase(key) == 1, "kind");
    } else {
        auto value = args["value"].toDouble();
        if (e.drivers.contains(key))
            require(e.drivers.at(key) != value, "kind", "REDUNDANT_CONSTRAINT");
        e.drivers[key] = value;
    }
    checkDrivers(e, true);
}
inline void verifyEdit(Entity &e, const Shape &previous) {
    if (e.drivers.empty())
        return;
    checkDrivers(e);
    if (e.drivers.contains("fixed"))
        require(parameters(previous) == parameters(e.shape), identifier(e.id),
                "CONSTRAINT_CONFLICT");
    if (e.drivers.contains("anchor"))
        require(previous.index() == e.shape.index() &&
                    (sketch::origin(e.shape) - sketch::origin(previous)).norm() <=
                        tolerance(sketch::origin(previous)),
                identifier(e.id), "CONSTRAINT_CONFLICT");
}
} // namespace cad
