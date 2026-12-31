#pragma once
#include "automation/service.h"
#include <functional>
namespace cad {
using Dispatch = std::function<Obj(QString, Obj)>;
int serve(Dispatch call, bool mcp);
int launch(QStringList args, bool mcp);
int output(Obj result);
} // namespace cad
