#pragma once
#include "document/association.h"
#include "geometry.h"
namespace cad {
sketch::Relation relation(int source, const Obj &args);
Obj linkData(const sketch::Relation &link);
Obj networkData(const sketch::Network &net);
void loadNetwork(sketch::Network &net, const Obj &data);
void solveNetwork(const sketch::Network &net, const Lookup &lookup,
                  const std::function<void(Entity)> &store);
} // namespace cad
