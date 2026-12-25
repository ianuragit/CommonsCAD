#pragma once
#include "geometry.h"
namespace cad {
Obj blockData(const Blocks &blocks);
void defineBlock(Blocks &blocks, Obj args);
void validateBlocks(const Blocks &blocks);
void resolveBlock(Entity &item, const Blocks &blocks, size_t &budget);
void changeBlocks(const Document &model, Patch &patch, const QString &command, Obj args,
                  Arr &modified, size_t &budget);
} // namespace cad
