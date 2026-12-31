#pragma once
#include "automation/service.h"
namespace cad {
Obj copyFragment(const Document &model, const Arr &ids);
void pasteFragment(const Document &model, Patch &patch, const Obj &args, Arr &created, bool commit,
                   size_t &budget);
} // namespace cad
