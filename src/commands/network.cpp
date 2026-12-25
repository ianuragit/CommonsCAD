#include "network.h"
#include "constraints.h"
namespace cad {
Obj networkData(const sketch::Network &net) {
    Arr parameters, links, bindings;
    for (auto &[name, expr] : net.parameters)
        parameters.append(Obj{{"name", QString::fromStdString(name)},
                              {"expression", QString::fromStdString(expr)}});
    for (auto &[id, link] : net.links)
        links.append(Obj{{"entity", identifier(id)},
                         {"other", identifier(link.source)},
                         {"kind", QString::fromStdString(link.kind)},
                         {"action", "set"}});
    for (auto &[key, expr] : net.bindings)
        bindings.append(Obj{{"entity", identifier(key.first)},
                            {"kind", QString::fromStdString(key.second)},
                            {"expression", QString::fromStdString(expr)},
                            {"action", "set"}});
    return {{"parameters", parameters}, {"links", links}, {"bindings", bindings}};
}
void loadNetwork(sketch::Network &net, const Obj &data) {
    auto read = [&](QString key, QString name, int limit, auto append) {
        auto rows = data[key].toArray();
        require(rows.size() <= limit, key, "RESOURCE_LIMIT");
        for (auto row : rows) {
            validate(row, schema(name)["inputSchema"].toObject(), key + ".");
            append(row.toObject());
        }
    };
    read("parameters", "parameter.define", 64, [&](const Obj &row) {
        auto name = row["name"].toString().toStdString();
        require(sketch::identifierValid(name), "name");
        net.parameters[name] = row["expression"].toString().toStdString();
    });
    read("links", "constraint.link", 256, [&](const Obj &row) {
        net.links[entityNumber(row["entity"])] = {entityNumber(row["other"]),
                                                  row["kind"].toString().toStdString()};
    });
    read("bindings", "constraint.bind", 256, [&](const Obj &row) {
        net.bindings[{entityNumber(row["entity"]), row["kind"].toString().toStdString()}] =
            row["expression"].toString().toStdString();
    });
    require(data == networkData(net), "network");
}
void solveNetwork(const sketch::Network &net, const Lookup &lookup,
                  const std::function<void(Entity)> &store) {
    try {
        require(net.links.size() <= 256 && net.bindings.size() <= 256 &&
                    net.parameters.size() <= 64,
                "network", "RESOURCE_LIMIT");
        sketch::Expressions values(net);
        values.values();
        auto fetch = [&](int id) {
            auto e = lookup(id);
            require(e, identifier(id), "CONSTRAINT_CONFLICT");
            return *e;
        };
        std::map<int, Entity> bound;
        for (auto &[key, expression] : net.bindings) {
            auto q = values.evaluate(expression);
            bool signedValue = key.second == "distanceX" || key.second == "distanceY";
            require(q.power == 1 && (signedValue || q.value > 0), identifier(key.first),
                    "INVALID_EXPRESSION");
            if (!bound.contains(key.first))
                bound.emplace(key.first, fetch(key.first));
            auto &e = bound.at(key.first);
            if (e.drivers.contains(key.second) && e.drivers.at(key.second) == q.value)
                continue;
            e.drivers[key.second] = q.value;
        }
        for (auto &[id, e] : bound) {
            if (e.drivers == fetch(id).drivers)
                continue;
            checkDrivers(e, true);
            store(std::move(e));
        }
        for (auto id : sketch::order(net)) {
            auto &link = net.links.at(id);
            auto e = fetch(id);
            auto source = fetch(link.source);
            auto before = parameters(e.shape);
            auto result = sketch::follow(e.shape, source.shape, link, e.drivers);
            require(result != sketch::Status::unsupported, identifier(id), "UNSUPPORTED_ENTITY");
            require(result != sketch::Status::redundant, identifier(id), "REDUNDANT_CONSTRAINT");
            require(result == sketch::Status::valid, identifier(id), "CONSTRAINT_CONFLICT");
            if (before != parameters(e.shape))
                store(std::move(e));
        }
    } catch (sketch::InvalidExpression &) {
        throw Failure{"INVALID_EXPRESSION", "expression"};
    } catch (sketch::DependencyCycle &) {
        throw Failure{"DEPENDENCY_CYCLE", "network"};
    }
}
} // namespace cad
