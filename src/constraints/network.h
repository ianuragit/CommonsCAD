#pragma once
#include "solver.h"
#include <functional>
#include <set>
namespace cad::sketch {
struct Relation {
    int source;
    std::string kind;
    Drivers dimensions{};
    bool operator==(const Relation &) const = default;
};
struct Network {
    std::map<int, Relation> links;
    std::map<std::string, std::string> parameters;
    std::map<std::pair<int, std::string>, std::string> bindings;
    bool operator==(const Network &) const = default;
};
struct Quantity {
    double value;
    int power;
    int anglePower = 0;
};
struct InvalidExpression {};
struct DependencyCycle {};
bool identifierValid(const std::string &key);
class Expressions {
    const Network &net;
    std::set<std::string> visiting;
    std::map<std::string, Quantity> cache;
    Quantity get(const std::string &name);

  public:
    explicit Expressions(const Network &network) : net(network) {}
    Quantity evaluate(const std::string &input);
    std::map<std::string, Quantity> values();
};
// One incoming geometric relation per primitive. Sources are solved before followers.
std::vector<int> order(const Network &network);
Status follow(Shape &target, const Shape &source, const Relation &link, const Drivers &drivers);
} // namespace cad::sketch
