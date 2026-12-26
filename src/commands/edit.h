#pragma once
#include "geometry.h"
namespace cad {
struct EditResult {
    std::vector<Entity> copies;
    bool modified = true;
};
EditResult corner(Entity &, Entity &, QString, const Obj &);
EditResult editEntity(Entity &target, QString name, const Obj &args, const Layers &layers);
} // namespace cad
