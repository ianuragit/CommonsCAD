#include "network.h"
#include <locale>
#include <sstream>
#include <string_view>
namespace cad::sketch {
namespace {
bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
struct Parser {
    std::string_view rest;
    std::function<Quantity(const std::string &)> ref;
    void skip() {
        while (!rest.empty() && rest.front() == ' ')
            rest.remove_prefix(1);
    }
    bool take(char c) {
        skip();
        if (rest.empty() || rest.front() != c)
            return false;
        rest.remove_prefix(1);
        return true;
    }
    Quantity atom() {
        bool negative = take('-');
        skip();
        if (rest.empty())
            throw InvalidExpression{};
        Quantity result{};
        if (take('(')) {
            result = sum();
            if (!take(')'))
                throw InvalidExpression{};
        } else if (letter(rest.front())) {
            size_t i = 1;
            while (i < rest.size() && (letter(rest[i]) || digit(rest[i])))
                ++i;
            result = ref(std::string(rest.substr(0, i)));
            rest.remove_prefix(i);
        } else {
            if (!digit(rest.front()) && rest.front() != '.')
                throw InvalidExpression{};
            // A fixed decimal separator also works with libc++ versions lacking floating
            // from_chars.
            std::istringstream number{std::string(rest)};
            number.imbue(std::locale::classic());
            if (!(number >> result.value))
                throw InvalidExpression{};
            rest.remove_prefix(number.eof() ? rest.size() : size_t(number.tellg()));
            skip();
            if (rest.starts_with("deg") || rest.starts_with("rad")) {
                result.anglePower = 1;
                if (rest.starts_with("deg"))
                    result.value *= fullTurn / 360;
                rest.remove_prefix(3);
            } else
                for (auto [unit, factor] : {std::pair{"mm", 1.}, std::pair{"cm", 10.},
                                            std::pair{"in", 25.4}, std::pair{"m", 1000.}})
                    if (rest.starts_with(unit)) {
                        rest.remove_prefix(std::string_view(unit).size());
                        result.power = 1;
                        result.value *= factor;
                        break;
                    }
        }
        if (negative)
            result.value = -result.value;
        return result;
    }
    Quantity product() {
        auto x = atom();
        while (true) {
            if (take('*')) {
                auto y = atom();
                x.value *= y.value;
                x.power += y.power;
                x.anglePower += y.anglePower;
            } else if (take('/')) {
                auto y = atom();
                if (y.value == 0)
                    throw InvalidExpression{};
                x.value /= y.value;
                x.power -= y.power;
                x.anglePower -= y.anglePower;
            } else
                return x;
            if (std::abs(x.power) > 8 || std::abs(x.anglePower) > 8 || !std::isfinite(x.value))
                throw InvalidExpression{};
        }
    }
    Quantity sum() {
        auto x = product();
        while (true) {
            bool sub = take('-');
            if (!sub && !take('+'))
                return x;
            auto y = product();
            if (x.power != y.power || x.anglePower != y.anglePower)
                throw InvalidExpression{};
            x.value += sub ? -y.value : y.value;
        }
    }
};
} // namespace
bool identifierValid(const std::string &key) {
    return !key.empty() && key.size() <= 32 && letter(key[0]) &&
           std::all_of(key.begin(), key.end(), [](char c) { return letter(c) || digit(c); });
}
Quantity Expressions::get(const std::string &name) {
    if (cache.contains(name))
        return cache.at(name);
    if (!net.parameters.contains(name))
        throw InvalidExpression{};
    if (!visiting.insert(name).second)
        throw DependencyCycle{};
    if (visiting.size() > 16)
        throw InvalidExpression{};
    auto q = evaluate(net.parameters.at(name));
    visiting.erase(name);
    return cache[name] = q;
}
Quantity Expressions::evaluate(const std::string &input) {
    if (input.size() > 96 || std::count(input.begin(), input.end(), '(') > 12)
        throw InvalidExpression{};
    Parser parser{input, [&](const auto &key) { return get(key); }};
    auto q = parser.sum();
    parser.skip();
    if (!parser.rest.empty() || !std::isfinite(q.value) || std::abs(q.value) > 1e9 || q.power < 0 ||
        q.anglePower < 0 || q.power + q.anglePower > 1)
        throw InvalidExpression{};
    return q;
}
std::map<std::string, Quantity> Expressions::values() {
    for (auto &[name, _] : net.parameters)
        get(name);
    return cache;
}
std::vector<int> order(const Network &net) {
    std::set<int> done;
    std::vector<int> sorted;
    for (auto &[id, _] : net.links) {
        std::vector<int> path;
        int current = id;
        while (net.links.contains(current) && !done.contains(current)) {
            if (path.size() >= net.links.size())
                throw DependencyCycle{};
            path.push_back(current);
            current = net.links.at(current).source;
        }
        for (auto i = path.rbegin(); i != path.rend(); ++i) {
            sorted.push_back(*i);
            done.insert(*i);
        }
    }
    return sorted;
}
Status follow(Shape &target, const Shape &source, const Relation &link, const Drivers &drivers) {
    if (freedom(target) < 0 || freedom(source) < 0)
        return Status::unsupported;
    auto kind = link.kind;
    auto a = std::get_if<Line>(&target);
    auto b = std::get_if<Line>(&source);
    auto disk = [](const Shape &s) -> std::optional<Circle> {
        if (auto c = std::get_if<Circle>(&s))
            return *c;
        if (auto arc = std::get_if<Arc>(&s))
            return Circle{arc->center, arc->radius};
        return {};
    };
    auto c = disk(target), d = disk(source);
    if (drivers.contains("fixed"))
        return Status::conflict;
    if (kind == "offset") {
        auto to = std::get_if<Node>(&target);
        auto from = std::get_if<Node>(&source);
        if (!from || !to || link.dimensions.empty())
            return Status::unsupported;
        if (drivers.contains("anchor"))
            return Status::conflict;
        // Coordinate equations alone may coincide. Only a length or direction
        // needs a non-degenerate displacement.
        if (!link.dimensions.contains("angle") && !link.dimensions.contains("length")) {
            auto dest = to->position;
            for (auto &[key, value] : link.dimensions) {
                if (key == "distanceX")
                    dest.x = from->position.x + value;
                else if (key == "distanceY")
                    dest.y = from->position.y + value;
                else
                    return Status::unsupported;
            }
            if (!dest.valid())
                return Status::conflict;
            to->position = dest;
            return Status::valid;
        }
        Line delta{from->position, to->position};
        if (!delta.valid() && !link.dimensions.contains("angle") &&
            !link.dimensions.contains("distanceX") && !link.dimensions.contains("distanceY"))
            return Status::conflict;
        auto result = solveLine(delta, link.dimensions, false);
        if (result == Status::valid)
            return result;
        result = solveLine(delta, link.dimensions, true);
        if (result == Status::valid)
            to->position = delta.end;
        return result;
    }
    if (a && b && (kind == "parallel" || kind == "perpendicular" || kind == "equal")) {
        auto combined = drivers;
        if (kind == "equal") {
            if (drivers.contains("length"))
                return std::abs(drivers.at("length") - b->length()) <= tolerance(a->start)
                           ? Status::redundant
                           : Status::conflict;
            combined["length"] = b->length();
        } else {
            auto v = b->end - b->start;
            if (kind == "perpendicular")
                v = {-v.y, v.x};
            if (v.dot(a->end - a->start) < 0)
                v = v * (-1);
            if (drivers.contains("horizontal") || drivers.contains("vertical") ||
                drivers.contains("angle")) {
                auto u = a->end - a->start;
                return std::abs(u.x * v.y - u.y * v.x) / v.norm() <= tolerance(a->start)
                           ? Status::redundant
                           : Status::conflict;
            }
            combined["angle"] = std::atan2(v.y, v.x);
        }
        if (solveLine(*a, combined, false) == Status::valid)
            return Status::valid;
        return solveLine(*a, combined, true);
    } else if (c && d && kind == "equal") {
        if (drivers.contains("radius") || drivers.contains("diameter"))
            return std::abs(c->radius - d->radius) <= tolerance(c->center) ? Status::redundant
                                                                           : Status::conflict;
        if (auto circle = std::get_if<Circle>(&target))
            circle->radius = d->radius;
        else
            std::get<Arc>(target).radius = d->radius;
    } else {
        if (drivers.contains("anchor"))
            return Status::conflict;
        auto old = origin(target);
        Point dest;
        if (kind == "concentric" && c && d)
            dest = d->center;
        else if (kind == "coincident")
            dest = b ? b->end : origin(source);
        else if (kind == "midpoint" && b)
            dest = (b->start + b->end) * .5;
        else if (kind == "tangent" && a && d) {
            // Preserve direction and length. Translate the line along its
            // normal only when the finite segment can contain the contact.
            auto v = a->end - a->start;
            auto t = (d->center - a->start).dot(v) / v.dot(v);
            if (t < 0 || t > 1)
                return Status::conflict;
            auto foot = a->start + v * t;
            Point n{-v.y / v.norm(), v.x / v.norm()};
            auto contact = d->center + n * ((foot - d->center).dot(n) < 0 ? -d->radius : d->radius);
            if (auto arc = std::get_if<Arc>(&source);
                arc && arc->distance(contact) > tolerance(contact))
                return Status::conflict;
            dest = old + (contact - foot);
        } else if ((kind == "pointOn" && std::holds_alternative<Node>(target)) ||
                   (kind == "tangent" && c)) {
            Point contact;
            if (b) {
                auto v = b->end - b->start;
                auto t = (old - b->start).dot(v) / v.dot(v);
                if (c && (t < 0 || t > 1))
                    return Status::conflict;
                contact = dest = b->start + v * std::clamp(t, 0., 1.);
                if (c) {
                    Point normal{-v.y, v.x};
                    dest = dest +
                           normal * ((normal.dot(old - dest) < 0 ? -1 : 1) * c->radius / v.norm());
                }
            } else if (d) {
                auto delta = old - d->center;
                if (delta.norm() <= tolerance(old))
                    return Status::conflict;
                contact = d->center + delta * (d->radius / delta.norm());
                if (auto arc = std::get_if<Arc>(&source);
                    arc && arc->distance(contact) > tolerance(contact))
                    return Status::conflict;
                dest = d->center + delta * ((d->radius + (c ? c->radius : 0)) / delta.norm());
            } else
                return Status::unsupported;
            if (auto arc = std::get_if<Arc>(&target);
                arc && arc->distance(old + (contact - dest)) > tolerance(contact))
                return Status::conflict;
        } else
            return Status::unsupported;
        if ((dest - old).norm() <= tolerance(old))
            return Status::valid;
        std::visit([&](auto &s) { translate(s, dest - old); }, target);
    }
    if (!std::visit([](auto &s) { return s.valid(); }, target))
        return Status::conflict;
    return project(target, drivers, false);
}
} // namespace cad::sketch
