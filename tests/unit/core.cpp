#include "automation/service.h"
#include <catch2/catch_test_macros.hpp>
using namespace cad;
TEST_CASE("discovery is available without a drawing grant") {
    DocumentService d;
    Session s;
    CHECK(d.call(s, "cad_session", {}).value("data").toObject()["inspect"] == false);
    CHECK(d.call(s, "cad_guide", {}).value("data").toObject()["instructions"] == guide());
    CHECK(d.call(s, "cad_session", {{"edit", true}}).value("error").toObject()["code"] ==
          "INVALID_ARGUMENT");
    CHECK(d.call(s, "cad_describe", {{"command", "shell"}}).value("error").toObject()["code"] ==
          "UNKNOWN_COMMAND");
}

TEST_CASE("edits are atomic, scoped, revision checked and idempotent") {
    DocumentService d;
    Session a{true, true}, b{true, false};
    auto line = schema("draw.line").value("example").toObject();
    auto circle = schema("draw.circle").value("example").toObject();
    Obj batch{{"api", 1},         {"doc", "d1"},
              {"baseRev", 0},     {"requestId", "first"},
              {"mode", "commit"}, {"commands", Arr{line, circle}}};
    auto execute = [&](Obj request) { return d.call(a, "cad_batch", request); };
    CHECK_FALSE(d.call(b, "cad_batch", batch)["ok"].toBool());
    auto invalid = circle;
    invalid["args"] = Obj{{"center", Arr{0, 1}}, {"radius", 0}};
    auto broken = batch;
    broken["commands"] = Arr{line, invalid, line};
    auto failure = execute(broken).value("error").toObject();
    CHECK(failure["step"] == 1);
    CHECK(failure["code"] == "DEGENERATE_GEOMETRY");
    CHECK(d.model().entities().empty());
    auto preview = batch;
    preview["mode"] = "preview";
    CHECK(execute(preview)["rev"] == 0);
    CHECK(d.model().nextId() == 1);
    auto committed = execute(batch);
    REQUIRE(committed["rev"] == 1);
    CHECK(execute(batch) == committed);
    CHECK(execute(broken).value("error").toObject()["code"] == "REQUEST_ID_CONFLICT");
    batch["requestId"] = "second";
    CHECK(execute(batch).value("error").toObject()["code"] == "STALE_REVISION");
    Obj query{{"api", 1}, {"doc", "d1"}, {"query", "measure"}};
    auto items = d.call(b, "cad_query", query).value("data").toObject()["items"].toArray();
    REQUIRE(items.size() == 2);
    CHECK(items.at(0).toObject()["lengthMm"] == 50);
    CHECK(std::abs(items.at(1).toObject()["areaMm2"].toDouble() - 78.53981633974483) < 1e-10);
    d.saved();
    Obj undo{{"api", 1},         {"doc", "d1"},    {"baseRev", 1},    {"requestId", "undo"},
             {"action", "undo"}, {"undoId", "u1"}, {"mode", "commit"}};
    b.edit = true;
    CHECK_FALSE(d.call(b, "cad_history", undo)["ok"].toBool());
    CHECK(d.call(a, "cad_history", undo)["rev"] == 2);
    CHECK(d.model().dirty());
    CHECK(d.model().entities().empty());
    undo["action"] = "redo";
    undo["baseRev"] = 2;
    undo["requestId"] = "redo";
    CHECK(d.call(a, "cad_history", undo)["rev"] == 3);
    CHECK_FALSE(d.model().dirty());
    CHECK(d.model().entities().back().id == 2);
    query["query"] = "changes";
    query["since"] = 1;
    CHECK(d.call(b, "cad_query", query).value("data").toObject()["changes"].toArray().size() == 2);
    b.revoke();
    CHECK_FALSE(d.call(b, "cad_query", query)["ok"].toBool());
    auto file = d.native();
    DocumentService reopened;
    REQUIRE(reopened.load(file)["ok"].toBool());
    CHECK(reopened.native() == file);
    file["extra"] = true;
    CHECK_FALSE(reopened.load(file)["ok"].toBool());
    CHECK(reopened.native() == d.native());
}
TEST_CASE("analytical geometry and limits") {
    Line line{{0, 0}, {3, 4}};
    CHECK(line.length() == 5);
    CHECK(line.distance({6, 8}) == 5);
    Circle circle{{2, 3}, 2};
    CHECK(circle.distance({2, 4}) == 1);
    CHECK_FALSE((Line{{1, 1}, {1, 1.00000000001}}.valid()));
    CHECK_FALSE((Circle{{1e9, 0}, 1}.valid()));
}
TEST_CASE("closed rectangle measurements and feature snaps") {
    auto r = construct("draw.rectangle", {{"min", Arr{0, 0}}, {"max", Arr{100, 50}}});
    auto rect = std::get<Rectangle>(r);
    CHECK(rect.area() == 5000);
    CHECK(rect.length() == 300);
    CHECK(rect.distance({50, 25}) == 25);
    CHECK(features(r).back().x == 50);
    CHECK(features(r).back().y == 25);
    CHECK_THROWS_AS(construct("draw.rectangle", {{"min", Arr{0, 0}}, {"max", Arr{0, 50}}}),
                    Failure);
}
TEST_CASE("all registered tools support validation, rollback, replay and serialization") {
    for (auto name : commands().keys()) {
        CAPTURE(name.toStdString());
        if (schema(name).contains("fixture"))
            continue;
        DocumentService d;
        Session s{true, true};
        auto example = schema(name).value("example").toObject();
        Obj input{{"api", 1},         {"doc", "d1"},     {"mode", "preview"},      {"baseRev", 0},
                  {"requestId", "a"}, {"command", name}, {"args", example["args"]}};
        REQUIRE(d.call(s, "cad_execute", input)["ok"].toBool());
        CHECK(d.model().entities().empty());
        input["mode"] = "commit";
        auto bad = input;
        bad["args"] = Obj{};
        CHECK_FALSE(d.call(s, "cad_execute", bad)["ok"].toBool());
        REQUIRE(d.call(s, "cad_execute", input)["ok"].toBool());
        auto original = d.native();
        Obj history{{"api", 1},         {"doc", "d1"},      {"mode", "commit"}, {"baseRev", 1},
                    {"requestId", "b"}, {"action", "undo"}, {"undoId", "u1"}};
        REQUIRE(d.call(s, "cad_history", history)["ok"].toBool());
        CHECK(d.model().entities().empty());
        history["baseRev"] = 2;
        history["requestId"] = "c";
        history["action"] = "redo";
        REQUIRE(d.call(s, "cad_history", history)["ok"].toBool());
        CHECK(d.native() == original);
        REQUIRE(d.load(original)["ok"].toBool());
        CHECK(d.native() == original);
    }
}
TEST_CASE("ordered references, shared layers, blocked translations and replay") {
    DocumentService d;
    Session a{true, true};
    auto layer = schema("layer.set").value("example").toObject();
    Obj line{{"command", "draw.line"},
             {"as", "edge"},
             {"args", Obj{{"start", Arr{0, 0}}, {"end", Arr{3, 4}}, {"layer", "Detail"}}}};
    Obj move{{"command", "modify.move"},
             {"args", Obj{{"entity", Obj{{"ref", "edge.entityId"}}}, {"delta", Arr{10, 20}}}}};
    Obj batch{{"api", 1},         {"doc", "d1"},      {"baseRev", 0},
              {"requestId", "1"}, {"mode", "commit"}, {"commands", Arr{layer, line, move}}};
    auto run = [&](Obj q) { return d.call(a, "cad_batch", q); };
    REQUIRE(run(batch)["ok"].toBool());
    CHECK(std::get<Line>(d.model().entities()[0].shape).end.y == 24);
    auto original = d.native();
    move = schema("modify.move").value("example").toObject();
    layer["args"] = Obj{{"name", "Detail"}, {"locked", true}, {"visible", false}};
    batch["commands"] = Arr{move, layer, move};
    batch["baseRev"] = 1;
    batch["requestId"] = "2";
    CHECK(run(batch).value("error").toObject()["code"] == "LOCKED_LAYER");
    CHECK(d.native() == original);
    batch["commands"] = Arr{move, layer};
    batch["mode"] = "preview";
    CHECK(run(batch)["ok"].toBool());
    CHECK(d.native() == original);
    batch["mode"] = "commit";
    REQUIRE(run(batch)["rev"] == 2);
    auto edited = d.native();
    CHECK(std::get<Line>(d.model().entities()[0].shape).end.x == 18);
    CHECK_FALSE(d.model().visible(d.model().entities()[0]));
    Obj history{{"api", 1},      {"doc", "d1"},         {"mode", "commit"},
                {"baseRev", 2},  {"requestId", "undo"}, {"action", "undo"},
                {"undoId", "u2"}};
    REQUIRE(d.call(a, "cad_history", history)["ok"].toBool());
    CHECK(d.native() == original);
    history["baseRev"] = 3;
    history["requestId"] = "redo";
    history["action"] = "redo";
    REQUIRE(d.call(a, "cad_history", history)["ok"].toBool());
    CHECK(d.native() == edited);
    REQUIRE(d.load(edited)["ok"].toBool());
    CHECK(d.native() == edited);
}
TEST_CASE("bounds index returns the same ordered hits as an exhaustive scan") {
    std::vector<Box> boxes;
    for (int i = 0; i < 1000; ++i) {
        double x = i % 29, y = i % 53;
        boxes.push_back({{x, y}, {x + 3, y + 1}});
    }
    SpatialIndex index(boxes);
    for (int i = 0; i < 53; ++i) {
        Box window{{2.4, double(i)}, {4.5, i + 0.1}};
        std::vector<size_t> expected;
        for (size_t j = 0; j < boxes.size(); ++j)
            if (boxes[j].overlaps(window))
                expected.push_back(j);
        CHECK(index.query(window) == expected);
    }
}
TEST_CASE("undo beyond one hundred changes retains IDs, saved state and journal bounds") {
    DocumentService d;
    Session s{true, true};
    Obj q{{"api", 1},
          {"doc", "d1"},
          {"mode", "commit"},
          {"command", "draw.line"},
          {"args", Obj{{"start", Arr{0, 0}}, {"end", Arr{1, 0}}}}};
    for (int i = 0; i < 130; ++i) {
        q["requestId"] = QString::number(i);
        q["baseRev"] = i;
        REQUIRE(d.call(s, "cad_execute", q)["ok"].toBool());
        if (i == 1)
            d.saved();
    }
    for (int i = 0; i < 128; ++i) {
        Obj h{{"api", 1},
              {"doc", "d1"},
              {"mode", "commit"},
              {"action", "undo"},
              {"requestId", "h" + QString::number(i)},
              {"baseRev", 130 + i},
              {"undoId", "u" + QString::number(130 - i)}};
        REQUIRE(d.call(s, "cad_history", h)["ok"].toBool());
    }
    CHECK_FALSE(d.model().dirty());
    CHECK(d.model().entities().size() == 2);
    CHECK(d.model().nextId() == 131);
    CHECK(d.call(s, "cad_query", {{"api", 1}, {"doc", "d1"}, {"query", "changes"}, {"since", 0}})
              .value("error")
              .toObject()["code"] == "RESYNC_REQUIRED");
    q["requestId"] = "new";
    q["baseRev"] = 258;
    REQUIRE(d.call(s, "cad_execute", q)["ok"].toBool());
    CHECK_FALSE(d.model().top(true));
}
TEST_CASE("counterclockwise arc wraps through zero and respects endpoints") {
    auto arc = Arc::fromDirections({0, 0}, {3, -4}, {3, 4});
    REQUIRE(arc.valid());
    CHECK(std::abs(arc.length() - 9.272952180016122) < 1e-10);
    CHECK(std::abs(arc.bounds().high.x - 5) < 1e-12);
    CHECK(std::abs(arc.bounds().low.x - 3) < 1e-12);
    CHECK(std::abs(arc.distance({5, 0})) < 1e-12);
    CHECK(std::abs(arc.distance({-5, 0}) - std::sqrt(80.)) < 1e-12);
    CHECK_FALSE(Arc::fromDirections({0, 0}, {3, 0}, {9, 0}).valid());
    CHECK_FALSE(Arc::fromDirections({0, 0}, {3, 0}, {0, 0}).valid());
    CHECK(features(Shape{Node{{1, 2}}})[0].y == 2);
}
TEST_CASE("every registered primitive supports translation and serialization") {
    for (auto name : commands().keys()) {
        if (!name.startsWith("draw.") || schema(name).contains("fixture"))
            continue;
        CAPTURE(name.toStdString());
        auto args = schema(name).value("example").toObject()["args"].toObject();
        auto shape = construct(name, args);
        auto before = bounds(shape);
        std::visit([](auto &s) { translate(s, {5, -2}); }, shape);
        auto copy = construct("draw." + kind(shape), parameters(shape));
        if (auto guide = std::get_if<Construction>(&copy)) {
            CHECK(guide->start.x == 5);
            CHECK(guide->start.y == -2);
            CHECK(guide->clip({{10, 0}, {20, 10}}).has_value());
            CHECK(guide->clip({{-40, -40}, {-5, -5}}).has_value() == !guide->ray);
            continue;
        }
        CHECK(std::abs(bounds(copy).low.x - before.low.x - 5) < 1e-8);
        CHECK(std::abs(bounds(copy).high.y - before.high.y + 2) < 1e-8);
    }
}
#include "geometry/intersections.h"
TEST_CASE("discrete intersections, tangency and overlap are distinct") {
    Line axis{{-10, 0}, {10, 0}};
    Circle disk{{0, 0}, 5};
    auto hits = intersect(axis, disk);
    REQUIRE(hits.points.size() == 2);
    CHECK(hits.points[0].x == -5);
    CHECK(hits.points[1].x == 5);
    CHECK(intersect(axis, Line{{0, 0}, {20, 0}}).overlap);
    CHECK(intersect(axis, Line{{0, 1}, {20, 1.000000000001}}).points.empty());
    CHECK(intersect(axis, Line{{10, 0}, {11, 0}}).points.size() == 1);
    CHECK(intersect(disk, disk).overlap);
    CHECK(intersect(disk, Circle{{10, 0}, 5}).points.size() == 1);
    auto pair = intersect(disk, Circle{{6, 0}, 5});
    REQUIRE(pair.points.size() == 2);
    CHECK(pair.points.front().x == 3);
    CHECK(std::abs(pair.points.front().y) == 4);
    auto tangent = tangencies({10, 0}, disk);
    REQUIRE(tangent.size() == 2);
    for (auto p : tangent)
        CHECK(std::abs(p.dot(p - Point{10, 0})) < 1e-9);
}
TEST_CASE("profile construction retains analytical arcs and rotated ellipses") {
    auto make = [](QString name) {
        return construct(name, schema(name).value("example").toObject()["args"].toObject());
    };
    auto slot = std::get<Polyline>(make("draw.slot"));
    CHECK(std::abs(slot.length() - 40 - 6 * std::numbers::pi) < 1e-9);
    CHECK(std::abs(slot.signedArea() - 120 - 9 * std::numbers::pi) < 1e-9);
    auto circle = std::get<Circle>(make("draw.threePoint"));
    CHECK(circle.center.x == 10);
    CHECK(circle.center.y == 5);
    auto rounded = std::get<Polyline>(make("draw.profile"));
    CHECK(std::abs(rounded.signedArea() - 4900 - 25 * std::numbers::pi) < 1e-9);
    Ellipse e{{1, 2}, 8, 3, fullTurn / 4, 0, fullTurn};
    CHECK(std::abs(e.bounds().low.x + 2) < 1e-9);
    CHECK(std::abs(e.bounds().high.y - 10) < 1e-9);
    CHECK(e.distance(e.at(.91)) < 1e-9);
}
TEST_CASE("targeted command examples commit once, persist and undo") {
    for (auto name : commands().keys()) {
        auto rule = schema(name);
        if (!rule.contains("fixture"))
            continue;
        CAPTURE(name.toStdString());
        DocumentService service;
        Session session{true, true};
        auto call = [&](Obj step, int rev, QString mode = "commit") {
            step["api"] = 1;
            step["doc"] = "d1";
            step["baseRev"] = rev;
            step["mode"] = mode;
            step["requestId"] = QString::number(rev);
            return service.call(session, "cad_execute", step);
        };
        if (name == "modify.attribute") {
            REQUIRE(service
                        .call(session, "cad_batch",
                              {{"api", 1},
                               {"doc", "d1"},
                               {"mode", "commit"},
                               {"requestId", "setup"},
                               {"baseRev", 0},
                               {"commands", Arr{schema("block.define").value("example"),
                                                schema("draw.block").value("example")}}})["ok"]
                        .toBool());
        } else if (name == "modify.hatch" || name == "modify.reassociate") {
            auto outer = schema("draw.rectangle").value("example").toObject();
            outer["as"] = "boundary";
            auto hatch = schema("draw.hatch").value("example").toObject(),
                 args = hatch["args"].toObject();
            args["entity"] = Obj{{"ref", "boundary.entityId"}};
            hatch["args"] = args;
            REQUIRE(service
                        .call(session, "cad_batch",
                              {{"api", 1},
                               {"doc", "d1"},
                               {"requestId", "setup"},
                               {"mode", "commit"},
                               {"baseRev", 0},
                               {"commands", Arr{outer, hatch,
                                                schema("draw.rectangle").value("example")}}})["ok"]
                        .toBool());
        } else if (rule["example"].toObject()["args"].toObject().contains("other")) {
            double x = name == "modify.trim" ? 20 : name == "modify.extend" ? 60 : 0;
            auto segment = [](Arr a, Arr b) {
                return Obj{{"command", "draw.line"}, {"args", Obj{{"start", a}, {"end", b}}}};
            };
            Obj batch{{"api", 1},
                      {"doc", "d1"},
                      {"requestId", "setup"},
                      {"mode", "commit"},
                      {"baseRev", 0},
                      {"commands", Arr{segment({0, 0}, {40, 0}),
                                       segment({x, name == "modify.join" ? 0 : -10}, {x, 40})}}};
            REQUIRE(service.call(session, "cad_batch", batch)["ok"].toBool());
        } else
            REQUIRE(call(schema(rule["fixture"].toString()).value("example").toObject(), 0)["ok"]
                        .toBool());
        auto initial = service.native();
        auto example = rule["example"].toObject();
        if (rule["permission"] == "delete") {
            CHECK(call(example, 1).value("error").toObject()["code"] == "PERMISSION_DENIED");
            session.destructive = true;
        }
        auto invalid = example;
        auto args = example["args"].toObject();
        args["entity"] = "e99";
        invalid["args"] = args;
        CHECK_FALSE(call(invalid, 1)["ok"].toBool());
        CHECK(call(example, 1, "preview")["ok"].toBool());
        CHECK(service.native() == initial);
        REQUIRE(call(example, 1)["ok"].toBool());
        if (name == "modify.fillet") {
            auto &items = service.model().entities();
            REQUIRE(items.size() == 3);
            auto arc = std::get<Arc>(items[2].shape);
            CHECK(std::abs(arc.radius - 10) < 1e-8);
            auto a = std::get<Line>(items[0].shape), b = std::get<Line>(items[1].shape);
            CHECK((a.start - Point{10, 0}).norm() < 1e-9);
            CHECK((b.start - Point{0, 10}).norm() < 1e-9);
            CHECK(arc.distance(a.start) < 1e-9);
            CHECK(arc.distance(b.start) < 1e-9);
            CHECK(std::abs((a.end - a.start).dot(a.start - arc.center)) < 1e-8);
            CHECK(std::abs((b.end - b.start).dot(b.start - arc.center)) < 1e-8);
            CHECK((arc.center - Point{10, 10}).norm() < 1e-8);
            CHECK(std::abs(std::get<Line>(items[0].shape).start.x - 10) < 1e-9);
        }
        auto changed = service.native();
        DocumentService other;
        CHECK(other.load(changed)["ok"].toBool());
        CHECK(other.native() == changed);
        Obj h{{"api", 1},       {"doc", "d1"},      {"baseRev", 2},       {"action", "undo"},
              {"undoId", "u2"}, {"mode", "commit"}, {"requestId", "undo"}};
        REQUIRE(service.call(session, "cad_history", h)["ok"].toBool());
        CHECK(service.native() == initial);
        h["baseRev"] = 3;
        h["action"] = "redo";
        h["requestId"] = "redo";
        REQUIRE(service.call(session, "cad_history", h)["ok"].toBool());
        CHECK(service.native() == changed);
    }
}
TEST_CASE("quarter circle NURBS and interpolation are evaluated in model coordinates") {
    auto make = [](QString name) {
        return std::get<Spline>(
            construct(name, schema(name).value("example").toObject()["args"].toObject()));
    };
    auto quarter = make("draw.spline");
    for (int i = 0; i <= 100; ++i)
        CHECK(std::abs(quarter.at(i / 100.).norm() - 1) < 1e-12);
    CHECK(std::abs(quarter.length() - std::numbers::pi / 2) < .0001);
    auto fit = make("draw.fit");
    CHECK(fit.at(.5).x == 20);
    CHECK(fit.at(.5).y == 10);
    quarter.weights[0] = 0;
    CHECK_FALSE(quarter.valid());
}
TEST_CASE("linked measurements refresh, orphan and recover on replay") {
    DocumentService service;
    Session session{true, true, true};
    Obj outer{{"command", "draw.rectangle"},
              {"as", "outer"},
              {"args", Obj{{"min", Arr{0, 0}}, {"max", Arr{100, 50}}}}};
    Obj circle{{"command", "draw.circle"},
               {"as", "circle"},
               {"args", Obj{{"center", Arr{50, 25}}, {"radius", 10}}}};
    Obj ref{{"ref", "circle.entityId"}};
    Obj dim{{"command", "annotate.dimension.diameter"},
            {"args", Obj{{"entity", ref}, {"position", Arr{80, 30}}}}};
    Obj hatch{{"command", "draw.hatch"},
              {"args", Obj{{"entity", Obj{{"ref", "outer.entityId"}}},
                           {"pattern", "section"},
                           {"holes", Arr{ref}}}}};
    auto batch = [&](Arr commands, int rev) {
        return service.call(session, "cad_batch",
                            {{"api", 1},
                             {"doc", "d1"},
                             {"baseRev", rev},
                             {"requestId", QString::number(rev)},
                             {"mode", "commit"},
                             {"commands", commands}});
    };
    REQUIRE(batch({outer, circle, dim, hatch}, 0)["ok"].toBool());
    auto value = [&](int i) {
        return std::get<Annotation>(service.model().entities().at(i).shape);
    };
    CHECK(value(2).value == 20);
    CHECK(std::abs(value(3).value - 5000 + 100 * std::numbers::pi) < 1e-9);
    REQUIRE(
        batch({Obj{{"command", "modify.radius"}, {"args", Obj{{"entity", "e2"}, {"radius", 5}}}}},
              1)["ok"]
            .toBool());
    CHECK(value(2).value == 10);
    REQUIRE(batch({Obj{{"command", "modify.delete"}, {"args", Obj{{"entity", "e2"}}}}}, 2)["ok"]
                .toBool());
    CHECK(value(1).orphan);
    CHECK(value(2).orphan);
    REQUIRE(service
                .call(session, "cad_history",
                      {{"api", 1},
                       {"doc", "d1"},
                       {"baseRev", 3},
                       {"mode", "commit"},
                       {"requestId", "undo"},
                       {"undoId", "u3"},
                       {"action", "undo"}})["ok"]
                .toBool());
    CHECK_FALSE(value(2).orphan);
    CHECK(value(2).value == 10);
}
TEST_CASE("anchored rectangular sketch updates a linked dimension and rejects conflicting edits") {
    DocumentService service;
    Session session{true, true};
    auto batch = [&](Arr steps) {
        return service.call(session, "cad_batch",
                            {{"api", 1},
                             {"doc", "d1"},
                             {"baseRev", service.model().revision()},
                             {"mode", "commit"},
                             {"requestId", uuid()},
                             {"commands", steps}});
    };
    auto drive = [](QString kind, double value, QString action = "set") {
        return Obj{
            {"command", "constraint.set"},
            {"args", Obj{{"entity", "e1"}, {"kind", kind}, {"value", value}, {"action", action}}}};
    };
    auto state = [&]() {
        return service
            .call(session, "cad_query",
                  {{"api", 1}, {"doc", "d1"}, {"query", "constraints"}, {"ids", Arr{"e1"}}})["data"]
            .toObject()["items"]
            .toArray()
            .first()
            .toObject();
    };
    Obj rect{{"command", "draw.rectangle"},
             {"args", Obj{{"min", Arr{0, 0}}, {"max", Arr{100, 50}}}}};
    Obj dim{{"command", "annotate.dimension.horizontal"},
            {"args", Obj{{"entity", "e1"}, {"position", Arr{50, -10}}}}};
    REQUIRE(batch({rect})["ok"].toBool());
    CHECK(state()["degreesOfFreedom"] == 4);
    REQUIRE(batch({dim, drive("width", 100), drive("height", 50)})["ok"].toBool());
    CHECK(state()["status"] == "under");
    REQUIRE(batch({drive("anchor", 1), drive("width", 120)})["ok"].toBool());
    CHECK(state()["status"] == "fully");
    CHECK(state()["degreesOfFreedom"] == 0);
    CHECK(std::get<Annotation>(service.model().entities()[1].shape).value == 120);
    auto valid = service.native();
    auto conflict =
        batch({drive("height", 55), Obj{{"command", "modify.move"},
                                        {"args", Obj{{"entity", "e1"}, {"delta", Arr{2, 0}}}}}});
    CHECK(conflict["error"].toObject()["code"] == "CONSTRAINT_CONFLICT");
    CHECK(batch({drive("width", 120)})["error"].toObject()["code"] == "REDUNDANT_CONSTRAINT");
    CHECK(service.native() == valid);
    CHECK(service.model().revision() == 3);
    auto items = valid["geometry"].toArray();
    auto invalid = items.at(0).toObject();
    invalid["max"] = Arr{500, 50};
    items[0] = invalid;
    valid["geometry"] = items;
    CHECK_FALSE(service.load(valid)["ok"].toBool());
    REQUIRE(batch({drive("anchor", 1, "remove")})["ok"].toBool());
    CHECK(state()["degreesOfFreedom"] == 2);
}
TEST_CASE("dependent and contradictory sketch drivers are distinguished") {
    Shape s = Line{{0, 0}, {3, 4}};
    CHECK(sketch::project(s, {{"horizontal", 1}, {"length", 10}}, true) == sketch::Status::valid);
    CHECK(std::get<Line>(s).end.x == 10);
    CHECK(sketch::project(s, {{"horizontal", 1}, {"vertical", 1}}, true) ==
          sketch::Status::conflict);
    s = Circle{{0, 0}, 5};
    CHECK(sketch::project(s, {{"radius", 5}, {"diameter", 10}}, true) == sketch::Status::redundant);
    CHECK(sketch::project(s, {{"radius", 5}, {"diameter", 12}}, true) == sketch::Status::conflict);
}
#include "io/recovery.h"
#include <QTemporaryDir>
TEST_CASE("recovery survives owner exit and requires exclusive restore and explicit cleanup") {
    QTemporaryDir root;
    REQUIRE(root.isValid());
    Recovery other(root.path());
    Obj content;
    {
        Recovery owner(root.path());
        DocumentService d;
        Session user{true, true};
        Obj edit{{"api", 1},
                 {"doc", "d1"},
                 {"baseRev", 0},
                 {"requestId", "a"},
                 {"mode", "commit"},
                 {"command", "draw.point"},
                 {"args", Obj{{"position", Arr{1, 2}}}}};
        REQUIRE(d.call(user, "cad_execute", edit)["ok"].toBool());
        content = d.native();
        REQUIRE(owner.checkpoint(d));
        CHECK(other.available().empty());
    }
    auto list = other.available();
    REQUIRE(list.size() == 1);
    DocumentService restored;
    REQUIRE(other.restore(restored, list.first())["ok"].toBool());
    CHECK(restored.model().dirty());
    CHECK(restored.native() == content);
    Recovery second(root.path());
    CHECK_FALSE(second.restore(restored, list.first())["ok"].toBool());
    other.clear();
    CHECK(second.available().empty());
}
TEST_CASE("a tangent circle selects the requested side and touches both circles") {
    auto input = schema("draw.tangentCircle")["example"].toObject()["args"].toObject();
    for (auto side : {"left", "right"}) {
        input["side"] = side;
        auto c = std::get<Circle>(construct("draw.tangentCircle", input));
        CHECK(std::abs(c.center.norm() - 13) < 1e-9);
        CHECK(std::abs((c.center - Point{20, 0}).norm() - 13) < 1e-9);
        CHECK((c.center.y > 0) == (QString(side) == "left"));
    }
}
#include "commands/edit.h"
TEST_CASE("inserting vertices on signed bulges preserves geometry") {
    for (double k : {-.5, .5, -1., 1.}) {
        Entity e{1, Polyline{{{0, 0}, {10, 0}, {10, 10}}, {0, 0, k}, true}};
        auto &path = std::get<Polyline>(e.shape);
        double area = path.signedArea(), length = path.length();
        editEntity(e, "modify.insertVertex", {{"index", 2}, {"fraction", .3}}, {});
        REQUIRE(path.vertices.size() == 4);
        CHECK(std::abs(path.length() - length) < 1e-9);
        CHECK(std::abs(path.signedArea() - area) < 1e-9);
    }
}
TEST_CASE("layer reassignment covers staged and existing geometry and preserves IDs") {
    DocumentService service;
    Session s{true, true, false, true};
    auto batch = [&](Arr steps) {
        return service.call(s, "cad_batch",
                            {{"api", 1},
                             {"doc", "d1"},
                             {"baseRev", service.model().revision()},
                             {"mode", "commit"},
                             {"requestId", uuid()},
                             {"commands", steps}});
    };
    auto layer = schema("layer.set")["example"].toObject();
    auto rename = schema("layer.rename")["example"].toObject();
    Obj point{{"command", "draw.point"},
              {"args", Obj{{"position", Arr{1, 2}}, {"layer", "Detail"}}}};
    REQUIRE(batch({layer, point})["ok"].toBool());
    REQUIRE(batch({point, rename})["ok"].toBool());
    CHECK_FALSE(service.model().layers().contains("Detail"));
    for (auto &item : service.model().entities())
        CHECK(item.layer == "Notes");
    Obj remove{{"command", "layer.remove"}, {"args", Obj{{"name", "Notes"}, {"destination", "0"}}}};
    REQUIRE(batch({remove})["ok"].toBool());
    CHECK(service.model().layers().size() == 1);
    CHECK(service.model().entities().size() == 2);
    for (auto &item : service.model().entities())
        CHECK(item.layer == "0");
}
#include "geometry/picking.h"
TEST_CASE("containment, crossing and trimmed arc selection use geometry") {
    Box pick{{-1, -1}, {1, 1}};
    CHECK(windowHit(Line{{-5, 0}, {3, 0}}, pick, true));
    CHECK_FALSE(windowHit(Line{{-5, 0}, {3, 0}}, pick, false));
    CHECK_FALSE(windowHit(Circle{{}, 3}, pick, true));
    CHECK_FALSE(windowHit(Line{{-5, 1}, {1, 5}}, pick, true));
    CHECK(windowHit(Circle{{}, 1}, pick, false));
    Arc arc{{}, 5, 0, fullTurn / 2};
    CHECK_FALSE(windowHit(arc, {{-1, -6}, {1, -4}}, true));
    CHECK(windowHit(arc, {{-1, 4}, {1, 6}}, true));
    auto hits = intersections(edges(arc), edges(Line{{0, -9}, {0, 9}}));
    REQUIRE(hits.points.size() == 1);
    CHECK(hits.points[0].y == 5);
    CHECK(intersections(edges(arc), edges(Arc{{}, 5, fullTurn / 4, fullTurn / 2})).overlap);
}
TEST_CASE("drafting settings participate in batch undo and native validation") {
    DocumentService d;
    Session s{true, true};
    auto step = [](QString cmd, Obj args) { return Obj{{"command", cmd}, {"args", args}}; };
    auto initial = d.native();
    Arr commands{schema("layer.set")["example"],
                 step("layer.order", {{"name", "Detail"}, {"index", 0}}),
                 step("layer.isolate", {{"name", "Detail"}, {"enabled", true}}),
                 schema("ucs.define")["example"], schema("draw.point")["example"]};
    Obj request{{"api", 1},     {"doc", "d1"},          {"mode", "commit"},
                {"baseRev", 0}, {"requestId", "draft"}, {"commands", commands}};
    REQUIRE(d.call(s, "cad_batch", request)["ok"].toBool());
    auto &model = d.model();
    CHECK_FALSE(model.visible(model.entities().front()));
    CHECK(model.drafting().order.front() == "Detail");
    auto f = model.drafting().frame();
    CHECK((f.world({3, 2}) - Point{8, 23}).norm() < 1e-10);
    CHECK((f.local({8, 23}) - Point{3, 2}).norm() < 1e-10);
    auto snapshot = d.native();
    DocumentService restored;
    REQUIRE(restored.load(snapshot)["ok"].toBool());
    CHECK(restored.native() == snapshot);
    auto settings = snapshot["drafting"].toObject();
    settings["active"] = "missing";
    snapshot["drafting"] = settings;
    CHECK_FALSE(restored.load(snapshot)["ok"].toBool());
    REQUIRE(d.call(s, "cad_history",
                   {{"api", 1},
                    {"doc", "d1"},
                    {"mode", "commit"},
                    {"baseRev", 1},
                    {"requestId", "undo"},
                    {"action", "undo"},
                    {"undoId", "u1"}})["ok"]
                .toBool());
    CHECK(d.native() == initial);
}
TEST_CASE(
    "nested blocks propagate through two transformed instances and reject cycles atomically") {
    DocumentService d;
    Session s{true, true};
    auto run = [&](Arr steps) {
        return d.call(s, "cad_batch",
                      {{"api", 1},
                       {"doc", "d1"},
                       {"mode", "commit"},
                       {"baseRev", d.model().revision()},
                       {"requestId", uuid()},
                       {"commands", steps}});
    };
    auto define = [](QString name, Obj member) {
        return Obj{{"command", "block.define"},
                   {"args", Obj{{"name", name}, {"base", Arr{0, 0}}, {"members", Arr{member}}}}};
    };
    auto pin = [&](double radius) {
        return define("Pin", {{"type", "circle"}, {"center", Arr{0, 0}}, {"radius", radius}});
    };
    auto insert = [](double x) {
        return Obj{{"command", "draw.block"},
                   {"args", Obj{{"name", "Pair"},
                                {"layer", "Components"},
                                {"position", Arr{x, 20}},
                                {"scale", 2},
                                {"angle", fullTurn / 4}}}};
    };
    Obj member{
        {"type", "block"}, {"name", "Pin"}, {"position", Arr{4, 0}}, {"angle", 0}, {"scale", 1.5}};
    REQUIRE(run({Obj{{"command", "layer.set"},
                     {"args", Obj{{"name", "Components"}, {"visible", true}, {"locked", false}}}},
                 pin(2), define("Pair", member), insert(5), insert(15)})["ok"]
                .toBool());
    auto verify = [&](double radius) {
        int i = 0;
        for (auto &e : d.model().entities()) {
            CHECK(e.layer == "Components");
            auto ref = std::get<Block>(e.shape);
            auto circle = std::get<Circle>(ref.resolved->parts.front());
            CHECK((circle.center - Point{5. + 10 * i++, 28}).norm() < 1e-9);
            CHECK(circle.radius == radius);
        }
    };
    verify(6);
    REQUIRE(run({pin(3)})["ok"].toBool());
    verify(9);
    auto valid = d.native();
    member["name"] = "Pair";
    CHECK(run({pin(1), define("Pin", member)})["error"].toObject()["code"] == "BLOCK_CYCLE");
    CHECK(d.native() == valid);
    REQUIRE(d.call(s, "cad_history",
                   {{"api", 1},
                    {"doc", "d1"},
                    {"mode", "commit"},
                    {"requestId", "undo"},
                    {"baseRev", 2},
                    {"action", "undo"},
                    {"undoId", "u2"}})["ok"]
                .toBool());
    verify(6);
    Obj lock{{"command", "layer.set"},
             {"args", Obj{{"name", "Components"}, {"locked", true}, {"visible", true}}}};
    CHECK(run({lock, pin(7)})["error"].toObject()["code"] == "LOCKED_LAYER");
    verify(6);
    REQUIRE(
        run({Obj{{"command", "modify.explode"}, {"args", Obj{{"entity", "e1"}}}}})["ok"].toBool());
    CHECK(std::holds_alternative<Circle>(d.model().entities().front().shape));
    CHECK(d.model().entities().front().layer == "Components");
}
TEST_CASE("copy and paste remap source IDs without interpreting annotation text") {
    DocumentService d;
    Session s{true, true};
    auto batch = [&](Arr steps) {
        return d.call(s, "cad_batch",
                      {{"api", 1},
                       {"doc", "d1"},
                       {"mode", "commit"},
                       {"baseRev", d.model().revision()},
                       {"requestId", uuid()},
                       {"commands", steps}});
    };
    REQUIRE(batch({schema("draw.circle")["example"]})["ok"].toBool());
    REQUIRE(batch({schema("annotate.dimension.diameter")["example"]})["ok"].toBool());
    auto query = [&](Arr ids) {
        return d.call(s, "cad_query",
                      {{"api", 1}, {"doc", "d1"}, {"query", "fragment"}, {"ids", ids}});
    };
    CHECK(query({"e2"})["error"].toObject()["code"] == "INCOMPLETE_SELECTION");
    auto data = query({"e1", "e2"})["data"].toObject();
    Obj paste{{"command", "edit.paste"}, {"args", Obj{{"fragment", data}, {"delta", Arr{20, 4}}}}};
    REQUIRE(batch({paste})["ok"].toBool());
    REQUIRE(d.model().entities().size() == 4);
    auto &label = std::get<Annotation>(d.model().entities()[3].shape);
    CHECK(label.source == 3);
    CHECK(label.value == 10);
    CHECK(std::get<Circle>(d.model().entities()[2].shape).center.x == 30);
    auto valid = d.native();
    data["commands"] = Arr{paste};
    paste["args"] = Obj{{"fragment", data}, {"delta", Arr{0, 0}}};
    CHECK_FALSE(batch({paste})["ok"].toBool());
    CHECK(d.native() == valid);
}
TEST_CASE("endpoint choice selects nearest circle hit and arc extensions wrap") {
    Entity first{1, Line{{-20, 0}, {20, 0}}}, second{2, Circle{{0, 0}, 5}};
    corner(first, second, "modify.trim", {{"firstEnd", "end"}});
    CHECK(std::get<Line>(first.shape).end.x == 5);
    first.shape = Arc{{0, 0}, 10, fullTurn * .75, fullTurn * .1};
    second.shape = Line{{10, -2}, {10, 2}};
    corner(first, second, "modify.extend", {{"firstEnd", "end"}});
    auto arc = std::get<Arc>(first.shape);
    CHECK((arc.end() - Point{10, 0}).norm() < 1e-9);
    second.shape = Line{{100, 100}, {100, 110}};
    CHECK_THROWS_AS(corner(first, second, "modify.join", {}), Failure);
    second.shape = Line{{11, 1}, {10, 0}};
    auto joined = corner(first, second, "modify.join", {});
    auto &path = std::get<Polyline>(joined.copies[0].shape);
    CHECK(std::abs(path.length() - arc.length() - std::sqrt(2)) < 1e-9);
}

#include "document/association.h"
TEST_CASE("concave section, holes and dimension presentation are independent of measurement") {
    Polyline bracket{{{0, 0}, {100, 0}, {100, 20}, {20, 20}, {20, 80}, {0, 80}}, {}, true};
    Entity bore{1, Circle{{10, 70}, 4}, "0"};
    auto get = [&](int) { return &bore; };
    double area;
    REQUIRE(region(bracket, {1}, get, area));
    CHECK(std::abs(area - 3200 + 16 * std::numbers::pi) < 1e-9);
    bore.shape = Circle{{50, 50}, 4};
    CHECK_FALSE(region(bracket, {1}, get, area));
    std::swap(bracket.vertices[1], bracket.vertices[4]);
    CHECK_FALSE(region(bracket, {}, get, area));
    auto a = std::get<Annotation>(
        construct("annotate.dimension.rotated", {{"entity", "e1"},
                                                 {"position", Arr{30, 20}},
                                                 {"axis", fullTurn / 4},
                                                 {"style", Obj{{"override", "REF"},
                                                               {"minus", .1},
                                                               {"alternate", true},
                                                               {"precision", 2},
                                                               {"decimalSeparator", "comma"},
                                                               {"tolerance", "limits"},
                                                               {"arrowType", "filled"}}}}));
    bore.shape = Line{{0, 0}, {30, 40}};
    REQUIRE(updateAnnotation(a, get));
    CHECK(std::abs(a.value - 40) < 1e-10);
    auto b = std::get<Annotation>(construct(creationCommand(kind(a)), parameters(a)));
    CHECK(b.overrideText == "REF");
    CHECK(b.alternate);
    CHECK(b.precision == 2);
    CHECK(b.minus == .1);
    CHECK(b.comma);
    CHECK(b.limits);
    CHECK(b.arrowType == "filled");
}

TEST_CASE("a layout scale lock and invalid paper bounds protect the stored sheet") {
    DocumentService service;
    Session s{true, true};
    auto req = schema("layout.define").value("example").toObject();
    auto execute = [&](int rev) {
        req["baseRev"] = rev;
        req["requestId"] = QString::number(rev);
        req["doc"] = "d1";
        req["mode"] = "commit";
        req["api"] = 1;
        return service.call(s, "cad_execute", req)["ok"].toBool();
    };
    REQUIRE(execute(0));
    auto before = service.native();
    auto args = req["args"].toObject();
    auto v = args["views"].toArray()[0].toObject();
    v["scale"] = .5;
    args["views"] = Arr{v};
    req["args"] = args;
    CHECK_FALSE(execute(1));
    v["scale"] = 1;
    v["corner"] = Arr{100, 400};
    args["views"] = Arr{v};
    req["args"] = args;
    CHECK_FALSE(execute(1));
    CHECK(service.native() == before);
}

TEST_CASE("named length drives a chain with atomic rollback on cycles, units and layer locks") {
    DocumentService service;
    Session session{true, true, true};
    int sequence = 0;
    auto run = [&](Arr steps) {
        return service.call(session, "cad_batch",
                            {{"api", 1},
                             {"doc", "d1"},
                             {"requestId", QString::number(++sequence)},
                             {"baseRev", service.model().revision()},
                             {"mode", "commit"},
                             {"commands", steps}});
    };
    auto step = [](QString id, Obj args) { return Obj{{"command", id}, {"args", args}}; };
    auto parameter = [&](QString key, QString expression) {
        return step("parameter.define", {{"name", key}, {"expression", expression}});
    };
    auto link = [&](Value target, Value source, QString kind) {
        return step("constraint.link",
                    {{"entity", target}, {"other", source}, {"action", "set"}, {"kind", kind}});
    };
    auto line = schema("draw.line").value("example").toObject();
    line["as"] = "master";
    auto follower = step("draw.line", {{"start", Arr{0, 10}}, {"end", Arr{1, 10}}, {"layer", "B"}});
    follower["as"] = "copy";
    Obj a{{"ref", "master.entityId"}}, b{{"ref", "copy.entityId"}};
    auto bind =
        step("constraint.bind",
             {{"entity", a}, {"kind", "length"}, {"expression", "Pitch * 2"}, {"action", "set"}});
    auto dim = step("annotate.dimension.aligned", {{"entity", b}, {"position", Arr{0, 25}}});
    auto layer = [&](bool locked) {
        return step("layer.set", {{"name", "B"}, {"visible", true}, {"locked", locked}});
    };
    REQUIRE(run({layer(false), line, follower, parameter("Unit", "1 in"),
                 parameter("Pitch", "Unit + 4.6 mm"), bind, link(b, a, "equal"), dim})["ok"]
                .toBool());
    auto value = [&]() {
        return std::get<Annotation>(service.model().entities().at(2).shape).value;
    };
    CHECK(std::abs(value() - 60) < 1e-8);
    REQUIRE(run({parameter("Unit", "2 cm")})["ok"].toBool());
    CHECK(std::abs(value() - 49.2) < 1e-8);
    auto native = service.native();
    DocumentService copy;
    REQUIRE(copy.load(native)["ok"].toBool());
    CHECK(copy.native() == native);
    auto failure = [&](Obj command) {
        return run({command}).value("error").toObject().value("code").toString();
    };
    CHECK(failure(parameter("Unit", "Pitch")) == "DEPENDENCY_CYCLE");
    CHECK(failure(parameter("Pitch", "Unit + 3")) == "INVALID_EXPRESSION");
    CHECK(failure(parameter("Pitch", "Unit / 0")) == "INVALID_EXPRESSION");
    CHECK(failure(link("e1", "e2", "parallel")) == "DEPENDENCY_CYCLE");
    CHECK(failure(step("modify.delete", {{"entity", "e1"}})) == "CONSTRAINT_CONFLICT");
    CHECK(service.native() == native);
    REQUIRE(run({layer(true)})["ok"].toBool());
    native = service.native();
    CHECK(failure(parameter("Unit", "9 mm")) == "LOCKED_LAYER");
    CHECK(service.native() == native);
}

TEST_CASE("directed geometric constraints preserve supported contact and reject invalid pairs") {
    using namespace sketch;
    Shape circle = Circle{{1, 8}, 2}, point = Node{{3, 1}}, segment = Line{{0, 0}, {10, 0}};
    CHECK(follow(circle, segment, {1, "tangent"}, {}) == Status::valid);
    CHECK(std::get<Circle>(circle).center.y == 2);
    CHECK(follow(point, segment, {1, "midpoint"}, {}) == Status::valid);
    CHECK(std::get<Node>(point).position.x == 5);
    CHECK(follow(point, circle, {1, "pointOn"}, {}) == Status::valid);
    CHECK(std::get<Circle>(circle).distance(std::get<Node>(point).position) < 1e-9);
    CHECK(follow(point, circle, {1, "perpendicular"}, {}) == Status::unsupported);
    CHECK(follow(circle, segment, {1, "coincident"}, {{"anchor", 1}}) == Status::conflict);
}

TEST_CASE("concurrent native writers and external deletion cannot overwrite an open revision") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    auto path = dir.filePath(QStringLiteral("板.cad2d"));
    FileRevision a, b;
    DocumentService one, two;
    REQUIRE(saveTracked(one, path, a)["ok"].toBool());
    REQUIRE(readDrawing(two, path, &b)["ok"].toBool());
    Session session{true, true};
    auto step = schema("draw.line").value("example").toObject();
    step["api"] = 1;
    step["doc"] = one.doc();
    step["baseRev"] = 0;
    step["requestId"] = "line";
    step["mode"] = "commit";
    REQUIRE(one.call(session, "cad_execute", step)["ok"].toBool());
    REQUIRE(saveTracked(one, path, a)["ok"].toBool());
    CHECK(saveTracked(two, path, b).value("error").toObject()["code"] == "FILE_CONFLICT");
    DocumentService verify;
    REQUIRE(readDrawing(verify, path)["ok"].toBool());
    CHECK(verify.native() == one.native());
    REQUIRE(QFile::remove(path));
    CHECK(saveTracked(one, path, a).value("error").toObject()["code"] == "FILE_CONFLICT");
    CHECK_FALSE(QFile::exists(path));
}

TEST_CASE("invalid nested native values never replace the active drawing") {
    DocumentService service;
    auto before = service.native();
    for (auto key : {"network", "layouts", "frames", "order", "active"}) {
        for (auto bad : Arr{true, -1, Obj{{"command", "draw.line"}}, Arr{false}, "<b>data</b>"}) {
            auto file = before;
            auto options = file.value("drafting").toObject();
            options[key] = bad;
            file["drafting"] = options;
            CHECK_FALSE(service.load(file)["ok"].toBool());
            CHECK(service.native() == before);
        }
    }
}

#include "geometry/contours.h"
TEST_CASE("offset join choice keeps analytical radii and rejects collapsed polygons") {
    Polyline box{{{0, 0}, {10, 0}, {10, 10}, {0, 10}}, {}, true};
    auto miter = offsetPath(box, 1, Join::Miter);
    REQUIRE(miter);
    CHECK(miter->signedArea() == 64);
    CHECK_FALSE(offsetPath(box, 6, Join::Miter));
    auto bevel = offsetPath(box, -1, Join::Bevel);
    REQUIRE(bevel);
    CHECK(bevel->signedArea() == 142);
    auto round = offsetPath(box, -1, Join::Round);
    REQUIRE(round);
    CHECK(std::abs(round->signedArea() - 140 - std::numbers::pi) < 1e-8);
    auto outer = offsetPath(*round, -1, Join::Round);
    REQUIRE(outer);
    CHECK(std::abs(outer->curve(1).radius - 2) < 1e-8);
    Entity e{1, box};
    editEntity(e, "modify.polyCorner", {{"index", 0}, {"size", 2}, {"operation", "fillet"}}, {});
    CHECK(std::abs(std::get<Polyline>(e.shape).curve(0).radius - 2) < 1e-9);
}
TEST_CASE("trim a picked circle sector and enumerate analytical tangent fillets") {
    Circle c{{0, 0}, 5};
    Line axis{{-20, 0}, {20, 0}};
    auto kept = trimCircle(c, axis, {0, 4});
    REQUIRE(kept);
    CHECK(kept->distance({0, -5}) < 1e-8);
    CHECK_FALSE(trimCircle(c, axis, {5, 0}));
    auto choices = tangentBlends(c, axis, 2);
    REQUIRE(choices.size() == 8);
    for (auto a : choices) {
        CHECK(std::abs(a.radius - 2) < 1e-9);
        CHECK(std::min(c.distance(a.start()), c.distance(a.end())) < 1e-8);
        CHECK(std::min(axis.distance(a.start()), axis.distance(a.end())) < 1e-8);
    }
    CHECK(tangentBlends(c, Circle{{12, 0}, 5}, 2).size() == 2);
    CHECK(tangentBlends(Arc{{0, 0}, 5, 0, fullTurn / 2}, axis, 2).size() < choices.size());
}

TEST_CASE("nested islands alternate material inside circular bulges independently of ID order") {
    Polyline disk{{{-10, 0}, {10, 0}}, {1, 1}, true};
    std::vector<Entity> items{
        {1, Rectangle{{-4, -4}, {4, 4}}}, {2, Circle{{0, 0}, 3}}, {3, Circle{{0, 0}, 1}}};
    auto lookup = [&](int id) { return byId(items, id); };
    double area = 0;
    REQUIRE(region(disk, {3, 1, 2}, lookup, area));
    CHECK(std::abs(area - (108 * std::numbers::pi - 64)) < 1e-9);
    items[2].shape = Circle{{2, 0}, 1};
    CHECK_FALSE(region(disk, {1, 2, 3}, lookup, area));
    items[2].shape = Circle{{9, 0}, 1};
    CHECK_FALSE(region(disk, {3}, lookup, area));
    items[2].shape = Circle{{15, 0}, 1};
    CHECK_FALSE(region(disk, {3}, lookup, area));
}

TEST_CASE("continued, baseline and angle dimensions retain feature references") {
    std::vector<Entity> model{{1, Polyline{{{0, 0}, {9, 1}, {20, 30}}, {}, false}},
                              {2, Line{{0, 0}, {1, 0}}},
                              {3, Line{{0, 0}, {1, 1}}}};
    auto get = [&](int id) { return byId(model, id); };
    Annotation mark;
    mark.source = 1;
    mark.type = "continued";
    mark.vertex = 2;
    REQUIRE(updateAnnotation(mark, get));
    CHECK(mark.value == 11);
    mark.type = "baseline";
    REQUIRE(updateAnnotation(mark, get));
    CHECK(mark.value == 20);
    mark.vertex = 5;
    CHECK_FALSE(updateAnnotation(mark, get));
    CHECK(mark.orphan);
    mark.type = "angle";
    mark.source = 2;
    mark.reference = 3;
    REQUIRE(updateAnnotation(mark, get));
    CHECK(std::abs(mark.value - fullTurn / 8) < 1e-12);
    model[2].shape = Line{{0, 2}, {10, 2}};
    CHECK_FALSE(updateAnnotation(mark, get));
}

TEST_CASE("line residuals distinguish incompatible, dependent and independent dimensions") {
    Line line{{2, 7}, {5, 3}};
    auto solve = [&](Drivers values) { return sketch::solveLine(line, values, true); };
    using sketch::Status;
    REQUIRE(solve({{"distanceX", -3}, {"length", 5}}) == Status::valid);
    CHECK(line.end.x == -1);
    CHECK(line.end.y == 3);
    CHECK(solve({{"distanceX", -3}, {"distanceY", -4}, {"length", 5}}) == Status::redundant);
    CHECK(solve({{"distanceX", -3}, {"distanceY", -4}, {"length", 6}}) == Status::conflict);
    CHECK(solve({{"distanceX", 9}, {"length", 6}}) == Status::conflict);
    CHECK(solve({{"angle", 0}, {"distanceY", 0}}) == Status::redundant);
    CHECK(solve({{"angle", 0}, {"distanceX", -1}}) == Status::conflict);
    CHECK(line.end.x == -1);
    REQUIRE(solve({{"angle", -fullTurn / 8}, {"distanceY", -4}}) == Status::valid);
    CHECK(std::abs(line.end.x - 6) < 1e-8);
    CHECK(std::abs(line.end.y - 3) < 1e-8);
    REQUIRE(solve({{"angle", 0}, {"length", 8}, {"anchor", 1}}) == Status::valid);
    CHECK(line.end.x == 10);
    CHECK(line.end.y == 7);
}

TEST_CASE(
    "a single parameter update solves coupled distances without invalid intermediate geometry") {
    DocumentService service;
    Session session{true, true};
    auto batch = [&](Arr steps) {
        return service.call(session, "cad_batch",
                            {{"api", 1},
                             {"doc", "d1"},
                             {"baseRev", service.model().revision()},
                             {"mode", "commit"},
                             {"requestId", uuid()},
                             {"commands", steps}});
    };
    auto parameter = [](QString value) {
        return Obj{{"command", "parameter.define"},
                   {"args", Obj{{"name", "Pitch"}, {"expression", value}}}};
    };
    auto bind = [](QString kind, QString formula) {
        return Obj{
            {"command", "constraint.bind"},
            {"args",
             Obj{{"entity", "e1"}, {"kind", kind}, {"expression", formula}, {"action", "set"}}}};
    };
    REQUIRE(batch({Obj{{"command", "draw.line"},
                       {"args", Obj{{"start", Arr{0, 0}}, {"end", Arr{3, 4}}}}}})["ok"]
                .toBool());
    auto result =
        batch({parameter("1 mm"), bind("distanceX", "-3 * Pitch"), bind("length", "5 * Pitch")});
    INFO(compact(result).toStdString());
    REQUIRE(result["ok"].toBool());
    REQUIRE(batch({parameter("10 mm")})["ok"].toBool());
    auto line = std::get<Line>(service.model().entities().front().shape);
    CHECK(line.end.x == -30);
    CHECK(line.end.y == 40);
    auto before = service.native();
    CHECK(batch({bind("distanceX", "6 * Pitch")})["error"].toObject()["code"] ==
          "CONSTRAINT_CONFLICT");
    CHECK(service.native() == before);
    DocumentService reopened;
    REQUIRE(reopened.load(before)["ok"].toBool());
    CHECK(reopened.native() == before);
}

#include "io/grant.h"
TEST_CASE("fresh file grants expire on replacement and revocation") {
    QTemporaryDir root;
    REQUIRE(root.isValid());
    auto target = root.filePath("résumé.cad2d");
    Session client{true, false};
    client.destination = newFileGrant(target);
    REQUIRE(validGrant(client.destination));
    DocumentService service;
    Obj input{{"api", 1},         {"doc", "d1"},      {"requestId", "save"},
              {"mode", "commit"}, {"action", "save"}, {"baseRev", 0}};
    QFile other(target);
    REQUIRE(other.open(QIODevice::NewOnly | QIODevice::WriteOnly));
    REQUIRE(other.write("other") == 5);
    other.close();
    CHECK(newFileGrant(target).isEmpty());
    CHECK(service.call(client, "cad_files", input)["error"].toObject()["code"] ==
          "PATH_NOT_GRANTED");
    REQUIRE(other.open(QIODevice::ReadOnly));
    CHECK(other.readAll() == "other");
    other.close();
    client.revoke();
    CHECK(service.call(client, "cad_files", input)["error"].toObject()["code"] ==
          "PERMISSION_DENIED");
#ifndef Q_OS_WIN
    REQUIRE(QDir(root.path()).mkdir("real"));
    auto alias = root.filePath("alias");
    REQUIRE(QFile::link(root.filePath("real"), alias));
    auto grant = newFileGrant(alias + "/drawing.cad2d");
    REQUIRE(validGrant(grant));
    REQUIRE(QFile::remove(alias));
    REQUIRE(QFile::link(root.path(), alias));
    CHECK(saveDrawing(service, grant, false)["ok"].toBool());
    CHECK(QFileInfo::exists(root.filePath("real/drawing.cad2d")));
    CHECK_FALSE(QFileInfo::exists(root.filePath("drawing.cad2d")));
#endif
}

TEST_CASE("instance attributes rotate, scale and reset independently of the block definition") {
    DocumentService service;
    Session owner{true, true};
    auto batch = [&](Arr steps) {
        return service.call(owner, "cad_batch",
                            {{"api", 1},
                             {"doc", "d1"},
                             {"baseRev", service.model().revision()},
                             {"requestId", uuid()},
                             {"mode", "commit"},
                             {"commands", steps}});
    };
    auto def = schema("block.define")["example"].toObject();
    auto ref = schema("draw.block")["example"].toObject();
    auto args = ref["args"].toObject();
    args["angle"] = fullTurn / 4;
    args["scale"] = 2;
    args["attributes"] = Arr{Obj{{"tag", "ID"}, {"value", "M12"}}};
    auto rotated = Obj{{"command", "draw.block"}, {"args", args}};
    REQUIRE(batch({def, ref, rotated})["ok"].toBool());
    auto label = [&](int i) {
        return std::get<Annotation>(
            std::get<Block>(service.model().entities()[i].shape).resolved->parts.back());
    };
    CHECK(label(0).text == "P1");
    CHECK(label(1).text == "M12");
    CHECK(label(1).height == 4);
    CHECK(label(1).rotation == fullTurn / 4);
    CHECK((label(1).position - Point{6, 0}).norm() < 1e-8);
    auto initial = service.native();
    auto edit = [](QString tag, QString action) {
        return Obj{
            {"command", "modify.attribute"},
            {"args", Obj{{"tag", tag}, {"action", action}, {"value", "M16"}, {"entity", "e2"}}}};
    };
    CHECK(batch({edit("missing", "set")})["error"].toObject()["code"] == "BLOCK_REFERENCE");
    auto replacement = def["args"].toObject();
    replacement.remove("attributes");
    def["args"] = replacement;
    CHECK(batch({def})["error"].toObject()["code"] == "BLOCK_REFERENCE");
    CHECK(service.native() == initial);
    REQUIRE(batch({edit("ID", "set")})["ok"].toBool());
    CHECK(label(0).text == "P1");
    CHECK(label(1).text == "M16");
    REQUIRE(batch({edit("ID", "reset")})["ok"].toBool());
    CHECK(label(1).text == "P1");
    auto explode = Obj{{"command", "modify.explode"}, {"args", Obj{{"entity", "e2"}}}};
    REQUIRE(batch({explode})["ok"].toBool());
    CHECK(std::get<Annotation>(service.model().entities().back().shape).text == "P1");
}

TEST_CASE("ellipse projection is bounded by the sweep and resolves the seam and minor axis") {
    Ellipse ellipse{{12, -6}, 1000, 2, .34, 0, fullTurn};
    for (double t : {-0.002, 0.00001, 1.2, 3.14, 4.8}) {
        auto n = rotated({std::cos(t) / ellipse.rx, std::sin(t) / ellipse.ry}, ellipse.angle);
        auto p = ellipse.at(t);
        CHECK((ellipse.nearest(p + n * (3 / n.norm())) - p).norm() < 1e-7);
    }
    CHECK(std::abs(ellipse.distance(ellipse.center) - 2) < 1e-8);
    ellipse.sweep = .4;
    CHECK((ellipse.nearest(ellipse.at(.5)) - ellipse.at(.4)).norm() < 1e-8);
    Document d({{1, Arc{{0, 0}, 10, 0, .2}}});
    Box central{{-1, -1}, {1, 1}};
    CHECK(d.within(central).empty());
    CHECK(d.nearFeatures(central).size() == 1);
}

TEST_CASE("interior trim preserves signed arcs and can split open paths or open closed paths") {
    Entity boundary{2, Circle{{10, 0}, 3}};
    Entity path{1, Polyline{{{0, 0}, {5, 0}, {15, 0}, {20, 0}}, {}, false}};
    auto original = path;
    auto edit = corner(path, boundary, "modify.trim", {{"pick", Arr{10, 0}}});
    REQUIRE(edit.copies.size() == 1);
    CHECK(std::get<Polyline>(path.shape).length() == 7);
    CHECK(std::get<Polyline>(edit.copies.front().shape).length() == 7);
    path = original;
    corner(path, boundary, "modify.trim", {{"firstEnd", "start"}});
    CHECK(std::get<Polyline>(path.shape).length() == 13);
    path = original;
    CHECK_THROWS_AS(corner(path, boundary, "modify.trim", {{"pick", Arr{7, 0}}}), Failure);
    boundary.shape = Line{{0, -12}, {0, 12}};
    for (double sign : {1., -1.}) {
        path.shape = Polyline{{{-10, 0}, {10, 0}}, {sign, sign}, true};
        corner(path, boundary, "modify.trim", {{"pick", Arr{10, 0}}});
        auto p = std::get<Polyline>(path.shape);
        REQUIRE_FALSE(p.closed);
        CHECK(std::abs(p.length() - 10 * std::numbers::pi) < 1e-9);
        CHECK(p.distance({-10, 0}) < 1e-8);
        CHECK(sign * p.bulge(0) > 0);
    }
}
TEST_CASE("parallel and overlapping limits reject trim and extend without moving endpoints") {
    for (auto cmd : {"modify.trim", "modify.extend"}) {
        for (double y : {0., 1e-13}) {
            Entity e{1, Line{{0, 0}, {10, 0}}}, other{2, Line{{2, 0}, {20, y}}};
            CHECK_THROWS_AS(corner(e, other, cmd, {{"firstEnd", "end"}}), Failure);
            auto l = std::get<Line>(e.shape);
            CHECK(l.valid());
            CHECK(l.start.x == 0);
            CHECK(l.end.x == 10);
        }
    }
}

TEST_CASE("stretch moves selected grips together and rejects duplicate grip indices") {
    Entity path{1, Polyline{{{0, 0}, {5, 0}, {5, 5}, {0, 5}}, {0, 1, 0, 0}, true}};
    Obj args{{"indices", Arr{1, 2}}, {"delta", Arr{5, 0}}};
    editEntity(path, "modify.stretch", args, {});
    auto p = std::get<Polyline>(path.shape);
    CHECK(p.vertices[1].x == 10);
    CHECK(p.vertices[2].x == 10);
    CHECK(p.vertices[0].x == 0);
    CHECK(p.curve(1).radius == 2.5);
    args["indices"] = Arr{1, 1};
    CHECK_THROWS_AS(editEntity(path, "modify.stretch", args, {}), Failure);
}
TEST_CASE("match copies style and layer while preserving text and destination geometry") {
    DocumentService d;
    Session s{true, true};
    auto batch = [&](Arr commands) {
        return d.call(s, "cad_batch",
                      {{"api", 1},
                       {"doc", "d1"},
                       {"mode", "commit"},
                       {"requestId", uuid()},
                       {"baseRev", d.model().revision()},
                       {"commands", commands}});
    };
    Obj layer{{"command", "layer.set"},
              {"args", Obj{{"name", "Notes"}, {"visible", true}, {"locked", false}}}};
    auto text = [](QString content, QString layer, double h) {
        return Obj{
            {"command", "draw.text"},
            {"args",
             Obj{{"layer", layer}, {"position", Arr{h, h}}, {"text", content}, {"height", h}}}};
    };
    REQUIRE(batch({layer, text("first", "0", 3), text("second", "Notes", 7)})["ok"].toBool());
    Obj match{{"command", "modify.match"},
              {"args", Obj{{"entity", "e1"}, {"other", "e2"}, {"fields", "both"}}}};
    REQUIRE(batch({match})["ok"].toBool());
    auto e = d.model().entities()[0];
    CHECK(e.layer == "Notes");
    auto a = std::get<Annotation>(e.shape);
    CHECK(a.text == "first");
    CHECK(a.height == 7);
    CHECK(a.position.x == 3);
}

TEST_CASE("compound associative section orients unordered edges and remaps every reference") {
    DocumentService d;
    Session s{true, true, true};
    auto batch = [&](Arr steps) {
        return d.call(s, "cad_batch",
                      {{"api", 1},
                       {"doc", "d1"},
                       {"mode", "commit"},
                       {"baseRev", d.model().revision()},
                       {"requestId", uuid()},
                       {"commands", steps}});
    };
    auto line = [](QString name, Arr a, Arr b) {
        return Obj{{"command", "draw.line"}, {"as", name}, {"args", Obj{{"start", a}, {"end", b}}}};
    };
    auto ref = [](QString name) { return Obj{{"ref", name + ".entityId"}}; };
    Obj top{{"command", "draw.arc"},
            {"as", "top"},
            {"args", Obj{{"center", Arr{5, 10}},
                         {"radius", 5},
                         {"startAngle", 0},
                         {"sweep", std::numbers::pi}}}};
    Obj hatch{{"command", "draw.hatch"},
              {"args", Obj{{"entity", ref("base")},
                           {"boundary", Arr{ref("top"), ref("left"), ref("right")}},
                           {"pattern", "solid"},
                           {"holes", Arr{}}}}};
    Arr steps{line("base", {0, 0}, {10, 0}), top, line("left", {0, 0}, {0, 10}),
              line("right", {10, 10}, {10, 0}), hatch};
    auto bad = steps;
    bad[2] = line("left", {0, 0}, {0, 9});
    CHECK(batch(bad)["error"].toObject()["code"] == "INVALID_REGION");
    CHECK(d.model().entities().empty());
    REQUIRE(batch(steps)["ok"].toBool());
    auto get = [&](size_t i) { return std::get<Annotation>(d.model().entities().at(i).shape); };
    REQUIRE(get(4).outline);
    CHECK(std::abs(get(4).value - 100 - 12.5 * std::numbers::pi) < 1e-9);
    CHECK(get(4).b.y == 15);
    auto valid = d.native();
    DocumentService other;
    REQUIRE(other.load(valid)["ok"].toBool());
    CHECK(other.native() == valid);
    auto copy = [&](Arr ids) {
        return d.call(s, "cad_query",
                      {{"api", 1}, {"doc", "d1"}, {"query", "fragment"}, {"ids", ids}});
    };
    CHECK(copy({"e1", "e5"})["error"].toObject()["code"] == "INCOMPLETE_SELECTION");
    auto data = copy({"e1", "e2", "e3", "e4", "e5"})["data"].toObject();
    REQUIRE(batch({Obj{{"command", "edit.paste"},
                       {"args", Obj{{"fragment", data}, {"delta", Arr{20, 0}}}}}})["ok"]
                .toBool());
    CHECK(get(9).boundary.front() == 7);
    CHECK(get(9).a.x == 20);
    REQUIRE(batch({Obj{{"command", "modify.move"},
                       {"args", Obj{{"entity", "e3"}, {"delta", Arr{1, 0}}}}}})["ok"]
                .toBool());
    CHECK(get(4).orphan);
    CHECK_FALSE(get(9).orphan);
    REQUIRE(d.call(s, "cad_history",
                   {{"api", 1},
                    {"doc", "d1"},
                    {"mode", "commit"},
                    {"baseRev", 3},
                    {"requestId", uuid()},
                    {"action", "undo"},
                    {"undoId", "u3"}})["ok"]
                .toBool());
    CHECK_FALSE(get(4).orphan);
    CHECK(get(4).value == get(9).value);
}

TEST_CASE("point distances use independent displacement dimensions and roll back conflicts") {
    DocumentService d;
    Session s{true, true};
    auto batch = [&](Arr steps) {
        return d.call(s, "cad_batch",
                      {{"api", 1},
                       {"doc", "d1"},
                       {"mode", "commit"},
                       {"baseRev", d.model().revision()},
                       {"requestId", uuid()},
                       {"commands", steps}});
    };
    auto link = [](Obj dims, QString action = "set") {
        return Obj{{"command", "constraint.link"},
                   {"args", Obj{{"entity", "e2"},
                                {"other", "e1"},
                                {"action", action},
                                {"kind", "offset"},
                                {"dimensions", dims}}}};
    };
    auto node = [](Arr xy) {
        return Obj{{"command", "draw.point"}, {"args", Obj{{"position", xy}}}};
    };
    REQUIRE(batch({node({0, 0}), node({3, -4})})["ok"].toBool());
    Obj dims{{"length", 10}, {"distanceX", 6}};
    REQUIRE(batch({link(dims)})["ok"].toBool());
    auto position = [&] { return std::get<Node>(d.model().entities()[1].shape).position; };
    CHECK(position().x == 6);
    CHECK(position().y == -8);
    Obj move{{"command", "modify.move"}, {"args", Obj{{"entity", "e1"}, {"delta", Arr{2, 3}}}}};
    REQUIRE(batch({move})["ok"].toBool());
    CHECK(position().x == 8);
    CHECK(position().y == -5);
    auto good = d.native();
    DocumentService other;
    REQUIRE(other.load(good)["ok"].toBool());
    CHECK(other.native() == good);
    auto constraints =
        d.call(s, "cad_query",
               {{"api", 1}, {"doc", "d1"}, {"query", "constraints"}, {"ids", Arr{"e2"}}})["data"]
            .toObject();
    CHECK(constraints["items"]
              .toArray()
              .first()
              .toObject()["link"]
              .toObject()["dimensions"]
              .toObject() == dims);
    CHECK(batch({move, link({{"length", 5}, {"distanceX", 6}})})["error"].toObject()["code"] ==
          "CONSTRAINT_CONFLICT");
    CHECK(batch({link({{"distanceY", -8}, {"distanceX", 6}, {"length", 10}})})["error"]
              .toObject()["code"] == "REDUNDANT_CONSTRAINT");
    CHECK(d.native() == good);
    REQUIRE(batch({link(dims, "remove"), move})["ok"].toBool());
    CHECK(position().y == -5);
}
TEST_CASE("tangency projections reject contacts outside a trimmed curve") {
    using namespace sketch;
    Shape arc = Arc{{0, 0}, 5, 0, fullTurn / 2};
    Shape above = Line{{-10, 9}, {10, 9}}, below = Line{{-10, -9}, {10, -9}};
    CHECK(follow(above, arc, {1, "tangent"}, {}) == Status::valid);
    CHECK(std::get<Line>(above).start.y == 5);
    CHECK(follow(below, arc, {1, "tangent"}, {}) == Status::conflict);
    Shape upper = Arc{{0, 16}, 3, fullTurn / 2, fullTurn / 2};
    CHECK(follow(upper, arc, {1, "tangent"}, {}) == Status::valid);
    CHECK(std::get<Arc>(upper).center.y == 8);
    CHECK(follow(arc, below, {1, "tangent"}, {}) == Status::conflict);
    CHECK(follow(arc, above, {1, "tangent"}, {}) == Status::valid);
    Shape lower = Node{{0, -12}};
    CHECK(follow(lower, arc, {1, "pointOn"}, {}) == Status::conflict);
    Shape point = Node{{0, 12}};
    CHECK(follow(point, arc, {1, "pointOn"}, {}) == Status::valid);
    CHECK(std::get<Node>(point).position.y == 5);
}

TEST_CASE("pinned fresh outputs reject a concurrent file and changed parent at commit") {
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    QDir root(folder.path());
    REQUIRE(root.mkdir("approved"));
    auto path = root.filePath("approved/profile.pdf");
    auto grant = newFileGrant(path);
    REQUIRE(validGrant(grant));
    {
        FreshOutput file(grant);
        auto out = file.open();
        REQUIRE(out);
        REQUIRE(out->write("first") == 5);
        QFile other(path);
        REQUIRE(other.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        REQUIRE(other.write("preserve") == 8);
        other.close();
        CHECK_FALSE(file.commit());
        REQUIRE(other.open(QIODevice::ReadOnly));
        CHECK(other.readAll() == "preserve");
        other.close();
        REQUIRE(other.remove());
    }
#ifndef Q_OS_WIN
    {
        FreshOutput file(grant);
        auto out = file.open();
        REQUIRE(out);
        REQUIRE(out->write("data") == 4);
        REQUIRE(root.rename("approved", "moved"));
        REQUIRE(root.mkdir("approved"));
        CHECK_FALSE(validGrant(grant));
        CHECK_FALSE(file.commit());
        CHECK_FALSE(QFile::exists(path));
    }
    CHECK(QDir(root.filePath("moved")).entryList(QDir::Files | QDir::Hidden).empty());
#else
    CHECK(newFileGrant(root.filePath("NUL.pdf")).isEmpty());
    CHECK(newFileGrant(root.filePath("file:stream.pdf")).isEmpty());
#endif
}

TEST_CASE("expired sessions drop pending grants and cannot replay a previous write") {
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    DocumentService service;
    Session s{true, true, false, true};
    auto path = folder.filePath("view.pdf");
    s.exportPath = newFileGrant(path);
    REQUIRE(validGrant(s.exportPath));
    Obj q{{"api", 1},
          {"doc", "d1"},
          {"baseRev", 0},
          {"mode", "commit"},
          {"requestId", "first"},
          {"command", "draw.line"},
          {"args", Obj{{"start", Arr{0, 0}}, {"end", Arr{10, 20}}}}};
    REQUIRE(service.call(s, "cad_execute", q)["ok"].toBool());
    s.expiry = QDeadlineTimer(0);
    CHECK(service.call(s, "cad_execute", q)["error"].toObject()["code"] == "PERMISSION_DENIED");
    CHECK(s.receipts.empty());
    CHECK(s.exportPath.isEmpty());
    CHECK_FALSE(s.destructive);
    CHECK(service
              .call(s, "cad_files",
                    {{"api", 1},
                     {"doc", "d1"},
                     {"baseRev", 1},
                     {"mode", "commit"},
                     {"requestId", "second"},
                     {"action", "export"}})["error"]
              .toObject()["code"] == "PERMISSION_DENIED");
    CHECK_FALSE(QFile::exists(path));
    CHECK(service.model().revision() == 1);
}

TEST_CASE("selection pages are invalidated on a selection-only change and preflight reports loss") {
    DocumentService d;
    Session s{true, true, true};
    REQUIRE(d.call(s, "cad_batch",
                   {{"api", 1},
                    {"doc", "d1"},
                    {"baseRev", 0},
                    {"mode", "commit"},
                    {"requestId", "create"},
                    {"commands",
                     Arr{schema("draw.line")["example"], schema("draw.circle")["example"]}}})["ok"]
                .toBool());
    d.setUiState({{"ids", Arr{"e2", "e1"}}, {"doc", "d1"}, {"rev", 1}});
    Obj query{{"api", 1}, {"doc", "d1"}, {"query", "entities"}, {"selected", true}, {"limit", 1}};
    auto first = d.call(s, "cad_query", query)["data"].toObject();
    REQUIRE(first["total"] == 2);
    query["cursor"] = first["cursor"];
    d.setUiState({{"ids", Arr{"e2"}}, {"doc", "d1"}, {"rev", 1}});
    CHECK(d.call(s, "cad_query", query)["error"].toObject()["code"] == "RESYNC_REQUIRED");
    query.remove("cursor");
    CHECK(d.call(s, "cad_query", query)["data"].toObject()["total"] == 1);
    auto driver = schema("constraint.set")["example"].toObject();
    REQUIRE(d.call(s, "cad_batch",
                   {{"api", 1},
                    {"doc", "d1"},
                    {"baseRev", 1},
                    {"mode", "commit"},
                    {"requestId", "drive"},
                    {"commands", Arr{driver}}})["ok"]
                .toBool());
    auto before = d.native();
    auto result =
        d.call(s, "cad_query",
               {{"api", 1}, {"doc", "d1"}, {"query", "validate"}, {"version", "2013"}})["data"]
            .toObject();
    CHECK(result["constrained"] == 1);
    CHECK(result["dxf"].toObject()["firstError"].toObject()["code"] == "LOSSY_EXPORT");
    CHECK(before == d.native());
}
TEST_CASE("a saved drawing survives full mixed history replay including layer properties") {
    DocumentService d;
    Session owner{true, true, true};
    auto run = [&](QString tool, Obj args) {
        args["api"] = 1;
        args["doc"] = "d1";
        args["baseRev"] = d.model().revision();
        args["requestId"] = uuid();
        args["mode"] = "commit";
        return d.call(owner, tool, args)["ok"].toBool();
    };
    auto initial = d.native();
    Obj middle;
    for (int i = 0; i < 120; ++i) {
        if (i % 2 == 0) {
            REQUIRE(run(
                "cad_execute",
                {{"command", "layer.set"},
                 {"args", Obj{{"name", "Parts"}, {"locked", false}, {"visible", i % 4 == 0}}}}));
        } else
            REQUIRE(run("cad_execute", schema("draw.line")["example"].toObject()));
        if (i == 59) {
            d.saved();
            middle = d.native();
        }
    }
    auto final = d.native();
    for (int i = 120; i >= 1; --i) {
        REQUIRE(run("cad_history", {{"action", "undo"}, {"undoId", "u" + QString::number(i)}}));
        CHECK(d.model().dirty() == (i != 61));
        if (i == 61)
            CHECK(d.native() == middle);
    }
    CHECK(d.native() == initial);
    for (int i = 1; i <= 120; ++i) {
        REQUIRE(run("cad_history", {{"action", "redo"}, {"undoId", "u" + QString::number(i)}}));
        CHECK(d.model().dirty() == (i != 60));
        if (i == 60)
            CHECK(d.native() == middle);
    }
    CHECK(d.native() == final);
    REQUIRE(run("cad_history", {{"action", "undo"}, {"undoId", "u120"}}));
    REQUIRE(run("cad_execute", schema("draw.circle")["example"].toObject()));
    CHECK_FALSE(d.model().top(true));
}

TEST_CASE("cooperative cancellation discards staged commands and permits a fresh retry") {
    DocumentService d;
    Session s{true, true};
    s.cancellation = std::make_shared<std::atomic_bool>(false);
    Arr commands;
    for (int i = 0; i < 32; ++i)
        commands.append(schema("draw.line")["example"]);
    Obj batch{{"api", 1},
              {"doc", "d1"},
              {"mode", "commit"},
              {"baseRev", 0},
              {"requestId", "geometry"},
              {"commands", commands}};
    s.progress = [&](int n, int total) {
        CHECK(total == 32);
        if (n == 16)
            s.cancellation->store(true);
    };
    auto reply = d.call(s, "cad_batch", batch);
    CHECK(reply["error"].toObject()["code"] == "CANCELLED");
    CHECK(reply["rev"] == 0);
    CHECK(d.model().entities().empty());
    CHECK(d.model().nextId() == 1);
    CHECK_FALSE(d.model().top());
    CHECK(s.receipts.empty());
    s.progress = {};
    s.cancellation->store(false);
    auto done = d.call(s, "cad_batch", batch);
    CHECK(done["rev"] == 1);
    CHECK(d.model().entities().size() == 32);
    CHECK(d.call(s, "cad_batch", batch) == done);
}

TEST_CASE(
    "precommit cancellation and inspection-only reconnect never transfer editing privileges") {
    DocumentService d;
    Session client{true, true}, reader{true, false}, stranger{};
    auto line = schema("draw.line")["example"].toObject();
    Obj batch{{"api", 1},
              {"doc", "d1"},
              {"baseRev", 0},
              {"mode", "commit"},
              {"requestId", "change1"},
              {"commands", Arr{line, line}}};
    auto id = d.call(client, "cad_session", {})["data"].toObject().value("session");
    REQUIRE(id.isString());
    Obj query{
        {"api", 1}, {"doc", "d1"}, {"query", "receipt"}, {"session", id}, {"requestId", "change1"}};
    auto lookup = [&] { return d.call(reader, "cad_query", query)["data"].toObject(); };
    client.confirmCommit = [] { return false; };
    CHECK(d.call(client, "cad_batch", batch)["error"].toObject()["code"] == "CANCELLED");
    CHECK(d.model().revision() == 0);
    CHECK(d.model().entities().empty());
    CHECK(lookup()["status"] == "unknown");
    client.confirmCommit = [] { return true; };
    REQUIRE(d.call(client, "cad_batch", batch)["ok"].toBool());
    client.revoke();
    CHECK(d.call(stranger, "cad_query", query)["error"].toObject()["code"] == "PERMISSION_DENIED");
    CHECK(d.call(client, "cad_query", query)["error"].toObject()["code"] == "PERMISSION_DENIED");
    CHECK(lookup() ==
          Obj{{"status", "committed"}, {"revision", 1}, {"tool", "cad_batch"}, {"undoId", "u1"}});
    CHECK(d.call(reader, "cad_batch", batch)["error"].toObject()["code"] == "PERMISSION_DENIED");
    query["session"] = uuid();
    CHECK(lookup()["status"] == "unknown");
}

TEST_CASE("angle units use an independent dimension and reject mixed or unbounded formulas") {
    using namespace sketch;
    Network net;
    net.parameters["Turn"] = "360 deg";
    Expressions values(net);
    auto quarter = values.evaluate("Turn / 4");
    CHECK(quarter.anglePower == 1);
    CHECK(quarter.power == 0);
    CHECK(std::abs(quarter.value - fullTurn / 4) < 1e-13);
    CHECK(values.evaluate("2 rad / 1 rad").value == 2);
    CHECK(values.evaluate("2 rad / 1 rad").anglePower == 0);
    CHECK(values.evaluate("2 mm * 4 rad / 1 rad").value == 8);
    for (auto expression : {"1 mm + 2 deg", "5 rad + 1", "1 deg * 2 rad", "1 mm / 2 rad",
                            "1 rad * 1 in", "1 deg / 0 rad"})
        CHECK_THROWS_AS(values.evaluate(expression), InvalidExpression);
}
TEST_CASE(
    "independent relation ranks, zero coordinate offsets and inconsistent duplicate drivers") {
    using namespace sketch;
    Shape a = Line{{0, 0}, {10, 0}}, b = Line{{1, 1}, {21, 1}};
    CHECK(follow(a, b, {1, "parallel"}, {{"horizontal", 1}}) == Status::redundant);
    CHECK(follow(a, b, {1, "perpendicular"}, {{"horizontal", 1}}) == Status::conflict);
    CHECK(follow(a, b, {1, "equal"}, {{"length", 10}}) == Status::conflict);
    Shape ring = Circle{{2, 2}, 10}, other = Circle{{4, 4}, 12};
    CHECK(follow(ring, other, {1, "equal"}, {{"radius", 10}}) == Status::conflict);
    Shape node = Node{{1, 1}}, originNode = Node{{0, 0}};
    CHECK(follow(node, originNode, {1, "offset", {{"distanceX", 0}, {"distanceY", 0}}}, {}) ==
          Status::valid);
    CHECK(std::get<Node>(node).position.norm() == 0);
}

#include "geometry/section.h"
TEST_CASE("analytic section rows split both senses of circular bulges and nested islands") {
    for (double sign : {1., -1.}) {
        Polyline profile;
        profile.closed = true;
        // Two semicircles form a disk. Split the top at the quadrant to
        // exercise the half-open endpoint convention with either winding.
        double k = std::tan(fullTurn / 16);
        profile.vertices = {{-10, 0}, {10, 0}, {0, 10}};
        profile.bulges = {1, k, k};
        if (sign < 0) {
            std::reverse(profile.vertices.begin(), profile.vertices.end());
            profile.bulges = {-k, -1, -k};
        }
        for (double angle : {0., fullTurn / 4, .138}) {
            SectionRows rows({-10, -10}, {10, 10}, {0, 0}, angle, 1, 4096);
            rows.add(profile);
            rows.add(Circle{{0, 0}, 4});
            rows.add(Circle{{0, 0}, 2});
            std::vector<double> widths;
            REQUIRE(rows.draw([&](Point a, Point b) {
                if (std::abs(rotated(a, -angle).y) < 1e-8)
                    widths.push_back((a - b).norm());
                CHECK(a.norm() < 10.000001);
                CHECK(b.norm() < 10.000001);
            }));
            REQUIRE(widths.size() == 3);
            CHECK(std::abs(widths[0] - 6) < 1e-8);
            CHECK(std::abs(widths[1] - 4) < 1e-8);
            CHECK(std::abs(widths[2] - 6) < 1e-8);
        }
    }
    SectionRows dense({0, 0}, {100, 50}, {}, 0, .001, 4096);
    CHECK_FALSE(dense.draw([](Point, Point) {}));
}
TEST_CASE("custom continuous PAT is bounded, validated, transformed and serialized") {
    Obj args{{"pattern", "custom"},   {"entity", "e1"},
             {"holes", Arr{}},        {"spacing", 4},
             {"angle", fullTurn / 4}, {"pat", "*Grid\n0,1,0,0,2\n90,0,0,0,6"}};
    auto mark = std::get<Annotation>(construct("draw.hatch", args));
    REQUIRE(mark.families.size() == 2);
    CHECK((mark.families[0].origin - Point{0, 2}).norm() < 1e-9);
    CHECK(mark.families[1].spacing == 12);
    CHECK(annotationData(mark)["pat"] == args["pat"]);
    for (QString value :
         {"*Empty", "90,0,0,1,0", "nan,0,0,1,1", "0,0,0,0,2,1,-1", "*x\n*y\n0,0,0,0,1"}) {
        args["pat"] = value;
        CHECK_THROWS_AS(construct("draw.hatch", args), Failure);
    }
    args["pattern"] = "solid";
    CHECK_THROWS_AS(construct("draw.hatch", args), Failure);
}

TEST_CASE("joining major and minor arcs preserves the circular boundary and signed traversal") {
    const auto pi = std::numbers::pi;
    Entity major{1, Arc{{2, -3}, 8, pi / 4, 1.5 * pi}};
    Entity minor{2, Arc{{2, -3}, 8, -pi / 4, .5 * pi}};
    auto path = std::get<Polyline>(corner(major, minor, "modify.join", {}).copies.at(0).shape);
    REQUIRE(path.closed);
    REQUIRE(path.count() == 2);
    CHECK(std::abs(path.length() - 16 * pi) < 1e-10);
    for (size_t i = 0; i < 2; ++i) {
        auto arc = path.curve(i);
        CHECK((arc.center - Point{2, -3}).norm() < 1e-10);
        CHECK(std::abs(arc.radius - 8) < 1e-10);
        CHECK(std::abs(arc.sweep - (i ? .5 : 1.5) * pi) < 1e-10);
    }
    // Only the starts meet. The major arc must reverse without changing its locus.
    auto start = std::get<Arc>(major.shape).start();
    Entity open{3, Polyline{{start, start + Point{5, 0}, start + Point{7, 2}}, {0, -.25}, false}};
    auto joined = std::get<Polyline>(corner(major, open, "modify.join", {}).copies.at(0).shape);
    REQUIRE_FALSE(joined.closed);
    REQUIRE(joined.count() == 3);
    CHECK(joined.bulge(0) < -1);
    CHECK(joined.bulge(1) == 0);
    CHECK(joined.bulge(2) == -.25);
    CHECK((joined.curve(0).center - Point{2, -3}).norm() < 1e-10);
    CHECK(std::abs(joined.length() - 12 * pi - std::get<Polyline>(open.shape).length()) < 1e-10);
}

TEST_CASE("unsupported DXF entities give bounded handle diagnostics without importing a prefix") {
    QTemporaryDir folder;
    auto path = folder.filePath("unsupported.dxf");
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write("0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1027\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n"
               "0\nSECTION\n2\nENTITIES\n0\nLINE\n10\n0\n20\n0\n11\n1\n21\n2\n"
               "0\nHATCH\n5\n3ab\n0\nUNTRUSTED\n5\nUNTRUSTED\n");
    for (int i = 0; i < 10; ++i)
        file.write("0\nLEADER\n5\n" + QByteArray::number(i + 100, 16) + "\n");
    file.write("0\nENDSEC\n0\nEOF\n");
    file.close();
    DocumentService service;
    auto before = service.native();
    auto reply = readDrawing(service, path);
    auto failure = reply["error"].toObject();
    REQUIRE(failure["code"] == "UNSUPPORTED_ENTITY");
    auto details = failure["details"].toObject();
    CHECK(details["unsupportedRecords"] == 12);
    CHECK(details["counts"].toObject()["LEADER"] == 10);
    CHECK(details["counts"].toObject()["OTHER"] == 1);
    CHECK(details["imported"] == 0);
    auto examples = details["examples"].toArray();
    REQUIRE(examples.size() == 8);
    CHECK(examples[0].toObject()["handle"] == "3AB");
    CHECK_FALSE(examples[1].toObject().contains("handle"));
    CHECK_FALSE(compact(reply).contains("UNTRUSTED"));
    CHECK(service.native() == before);
}

#include "geometry/curves.h"
TEST_CASE("finite curve intersections resolve tangency, clipped sweeps and subpixel crossings") {
    using namespace cad;
    const double pi = std::numbers::pi;
    Ellipse e{{12, -23}, 8, 2, pi / 3, 3 * pi / 2, pi};
    auto x = rotated({1, 0}, e.angle), y = rotated({0, 1}, e.angle);
    auto cut = intersect(Line{e.center - x * 20, e.center + x * 20}, e);
    REQUIRE(cut.points.size() == 1);
    CHECK((cut.points.front() - (e.center + x * 8)).norm() < 1e-10);
    auto contact = e.center + x * 8;
    CHECK(intersect(Line{contact - y * 8, contact + y * 8}, e).points.size() == 1);
    CHECK(intersect(Line{e.center - x * 9, e.center - x * 6}, e).points.empty());
    Spline curve{2, {{-1, 1}, {0, -1}, {1, 1}}, {1, 1, 1}, {0, 0, 0, 1, 1, 1}};
    auto tangent = intersect(Line{{-2, 0}, {2, 0}}, curve);
    REQUIRE(tangent.points.size() == 1);
    CHECK(tangent.points.front().norm() < 1e-10);
    auto pair = intersect(Line{{-2, .25}, {2, .25}}, curve);
    REQUIRE(pair.points.size() == 2);
    CHECK(std::abs(pair.points[0].x + .5) < 1e-10);
    CHECK(std::abs(pair.points[1].x - .5) < 1e-10);
    Point p = curve.at(.123);
    CHECK(windowHit(curve, {p - Point{1e-6, 1e-6}, p + Point{1e-6, 1e-6}}, true));
    CHECK_FALSE(windowHit(curve, {{-.02, .001}, {.02, .01}}, true));
    Spline flat{2, {{0, 0}, {2, 0}, {4, 0}}, {1, .25, 1}, {0, 0, 0, 1, 1, 1}};
    CHECK(intersect(Line{{1, 0}, {2, 0}}, flat).overlap);
    CHECK_FALSE(intersect(Line{{5, 0}, {6, 0}}, flat).overlap);
    CHECK(intersect(Line{{4, 0}, {6, 0}}, flat).points.size() == 1);
}

TEST_CASE("knot insertion splits rational geometry without disturbing either parameter interval") {
    Spline curve{3,
                 {{-3, 2}, {2, 8}, {10, 0}, {12, -3}, {14, 4}, {18, 1}, {20, 0}},
                 {1, .7, 2, 3, .75, 2, 1},
                 {2, 2, 2, 2, 3, 4, 4, 6, 6, 6, 6}};
    REQUIRE(curve.valid());
    for (double f : {.125, .25, .5, .875}) {
        Entity e{1, curve};
        auto split = editEntity(e, "modify.split", {{"fraction", f}}, {});
        REQUIRE(split.modified);
        REQUIRE(split.copies.size() == 1);
        auto &first = std::get<Spline>(e.shape);
        auto &second = std::get<Spline>(split.copies[0].shape);
        REQUIRE(first.valid());
        REQUIRE(second.valid());
        for (int i = 0; i <= 32; i++) {
            double t = i / 32.;
            CHECK((first.at(t) - curve.at(t * f)).norm() < 1e-10);
            CHECK((second.at(t) - curve.at(f + (1 - f) * t)).norm() < 1e-10);
        }
    }
    Entity reversed{1, curve};
    editEntity(reversed, "modify.reverse", {}, {});
    for (int i = 0; i <= 32; ++i)
        CHECK((std::get<Spline>(reversed.shape).at(i / 32.) - curve.at(1 - i / 32.)).norm() <
              1e-10);
    CHECK_FALSE(splitSpline(curve, 0));
    CHECK_FALSE(splitSpline(curve, 1));
    Spline arm{1, {{25, 2}, {30, 3}}, {5, 2}, {0, 0, 1, 1}};
    double adjacent = std::nextafter(25., 0.);
    Line pick{{adjacent, -10}, {adjacent, 10}};
    auto contact = intersections({arm}, {pick});
    REQUIRE(contact.points.size() == 1);
    CHECK((contact.points.front() - Point{25, 2}).norm() < 1e-12);
    CHECK(intersections({pick}, {arm}).points.size() == 1);
    CHECK(intersections({arm}, {Line{{24.999, -10}, {24.999, 10}}}).points.empty());
    auto hits = intersect(Line{{0, 0}, {22, 0}}, curve);
    REQUIRE(hits.points.size() >= 2);
    for (auto q : hits.points)
        CHECK(std::abs(q.y) < 1e-8);
    Ellipse ellipse{{1, 2}, 8, 3, .3, 5.8, 2};
    Entity partial{1, ellipse};
    auto result = editEntity(partial, "modify.split", {{"fraction", .35}}, {});
    auto &tail = std::get<Ellipse>(result.copies.at(0).shape);
    CHECK((tail.at(tail.startAngle) - ellipse.at(6.5)).norm() < 1e-10);
    CHECK(std::abs(tail.sweep - 1.3) < 1e-12);
}

TEST_CASE("closed point offsets solve together with fixed anchors and atomic rollback") {
    DocumentService d;
    Session s{true, true};
    auto batch = [&](Arr rows, QString mode = "commit") {
        return d.call(s, "cad_batch",
                      {{"doc", "d1"},
                       {"api", 1},
                       {"mode", mode},
                       {"baseRev", d.model().revision()},
                       {"requestId", uuid()},
                       {"commands", rows}});
    };
    auto node = [](int x, int y) {
        return Obj{{"command", "draw.point"}, {"args", Obj{{"position", Arr{x, y}}}}};
    };
    auto offset = [](int a, int b, Obj dimensions) {
        return Obj{{"command", "constraint.link"},
                   {"args", Obj{{"action", "set"},
                                {"entity", identifier(a)},
                                {"other", identifier(b)},
                                {"kind", "offset"},
                                {"dimensions", dimensions}}}};
    };
    auto fixed =
        Obj{{"command", "constraint.set"},
            {"args", Obj{{"action", "set"}, {"entity", "e1"}, {"kind", "fixed"}, {"value", 1}}}};
    auto seed = batch({node(0, 0), node(5, 1), node(5, 4), node(0, 0)});
    REQUIRE(seed["ok"].toBool());
    Arr links{fixed, offset(2, 1, {{"length", 4}, {"distanceY", 0}}), offset(3, 2, {{"length", 3}}),
              offset(1, 3, {{"length", 5}}), offset(4, 3, {{"distanceX", 2}, {"distanceY", 1}})};
    auto original = d.native();
    auto preview = batch(links, "preview");
    INFO(compact(preview).constData());
    REQUIRE(preview["ok"].toBool());
    CHECK(d.native() == original);
    auto result = batch(links);
    REQUIRE(result["ok"].toBool());
    auto p = [&](int id) { return std::get<Node>(d.model().entities()[id - 1].shape).position; };
    CHECK(p(1).norm() == 0);
    CHECK((p(2) - Point{4, 0}).norm() < 1e-7);
    CHECK((p(3) - Point{4, 3}).norm() < 1e-7);
    CHECK((p(4) - Point{6, 4}).norm() < 1e-7);
    auto data =
        d.call(s, "cad_query",
               {{"api", 1}, {"doc", "d1"}, {"query", "component"}, {"ids", Arr{"e4"}}})["data"]
            .toObject();
    CHECK(data["status"] == "fully");
    CHECK(data["cyclic"] == true);
    CHECK(data["root"] == "e1");
    auto good = d.native();
    DocumentService copy;
    REQUIRE(copy.load(good)["ok"].toBool());
    CHECK(copy.native() == good);
    auto dependent = offset(3, 2, {{"distanceX", 0}, {"distanceY", 3}});
    CHECK(batch({dependent})["error"].toObject()["code"] == "REDUNDANT_CONSTRAINT");
    CHECK(batch({offset(1, 3, {{"length", 6}}), dependent})["error"].toObject()["code"] ==
          "CONSTRAINT_CONFLICT");
    CHECK(d.native() == good);
    CHECK(d.model().revision() == 2);
    CHECK(d.call(s, "cad_history",
                 {{"api", 1},
                  {"doc", "d1"},
                  {"action", "undo"},
                  {"undoId", "u2"},
                  {"baseRev", 2},
                  {"mode", "commit"},
                  {"requestId", uuid()}})["ok"]
              .toBool());
    CHECK(d.native() == original);
}
