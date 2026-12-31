#include "network.h"
#include "constraints.h"
#include "constraints/loops.h"
namespace cad {
sketch::Relation relation(int source, const Obj &args) {
    sketch::Relation result{source, args["kind"].toString().toStdString()};
    if (result.kind == "offset") {
        auto dims = args["dimensions"].toObject();
        require(!dims.empty(), "dimensions", "MISSING_ARGUMENT");
        for (auto i = dims.begin(); i != dims.end(); ++i)
            result.dimensions[i.key().toStdString()] = i.value().toDouble();
    } else
        require(!args.contains("dimensions"), "dimensions");
    return result;
}
Obj linkData(const sketch::Relation &link) {
    Obj row{{"other", identifier(link.source)}, {"kind", QString::fromStdString(link.kind)}};
    if (!link.dimensions.empty()) {
        Obj dims;
        for (auto &[key, value] : link.dimensions)
            dims[QString::fromStdString(key)] = value;
        row["dimensions"] = dims;
    }
    return row;
}
Obj networkData(const sketch::Network &net) {
    Arr parameters, links, bindings;
    for (auto &[name, expr] : net.parameters)
        parameters.append(Obj{{"name", QString::fromStdString(name)},
                              {"expression", QString::fromStdString(expr)}});
    for (auto &[id, link] : net.links) {
        auto row = linkData(link);
        row["entity"] = identifier(id);
        row["action"] = "set";
        links.append(row);
    }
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
        net.links[entityNumber(row["entity"])] = relation(entityNumber(row["other"]), row);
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
            bool angular = key.second == "angle";
            require(angular ? q.anglePower == 1 && std::abs(q.value) <= fullTurn
                            : q.power == 1 && (signedValue || q.value > 0),
                    identifier(key.first), "INVALID_EXPRESSION");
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
        // A functional graph consists of trees and at most one cycle
        // per connected component. Solve the cycle before its followers.
        auto forest = net;
        std::set<int> visited;
        for (auto &[start, _] : net.links) {
            std::vector<int> path;
            int current = start;
            while (net.links.contains(current) && visited.insert(current).second) {
                path.push_back(current);
                current = net.links.at(current).source;
            }
            auto loop = std::find(path.begin(), path.end(), current);
            if (loop == path.end())
                continue;
            std::vector<int> ids(loop, path.end());
            require(ids.size() <= 32, identifier(current), "RESOURCE_LIMIT");
            std::vector<sketch::LoopPoint> points;
            std::vector<Drivers> dimensions;
            for (int id : ids) {
                auto e = fetch(id);
                auto point = std::get_if<Node>(&e.shape);
                auto &link = net.links.at(id);
                if (!point || link.kind != "offset")
                    throw sketch::DependencyCycle{};
                points.push_back(
                    {point->position, e.drivers.contains("fixed") || e.drivers.contains("anchor")});
                dimensions.push_back(link.dimensions);
                forest.links.erase(id);
            }
            auto result = sketch::solveLoop(points, dimensions);
            auto field = identifier(ids[result.entity]);
            require(result.status != sketch::Status::redundant, field, "REDUNDANT_CONSTRAINT");
            require(result.status == sketch::Status::valid, field, "CONSTRAINT_CONFLICT");
            for (size_t i = 0; i < ids.size(); ++i) {
                auto e = fetch(ids[i]);
                auto &q = std::get<Node>(e.shape).position;
                if (q.x == points[i].position.x && q.y == points[i].position.y)
                    continue;
                q = points[i].position;
                store(std::move(e));
            }
        }
        for (auto id : sketch::order(forest)) {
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
