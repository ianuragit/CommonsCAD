#include "automation/service.h"
#include "io/dxf.h"
#include "io/svg.h"
#include <catch2/catch_test_macros.hpp>
#include <random>

using namespace cad;
TEST_CASE("bounded parser mutation corpus preserves a valid document on failure") {
    DocumentService original;
    Session owner{true, true};
    auto line = schema("draw.line")["example"].toObject();
    auto result = original.call(owner, "cad_batch",
                                {{"api", 1},
                                 {"doc", "d1"},
                                 {"baseRev", 0},
                                 {"requestId", "seed"},
                                 {"mode", "commit"},
                                 {"commands", Arr{line}}});
    REQUIRE(result["ok"].toBool());
    auto snapshot = original.native();
    QByteArray seeds[] = {
        compact(snapshot), writeDxf(original.model(), 2013),
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="100mm" height="100mm" viewBox="0 0 100 100"><line x1="0" y1="0" x2="3" y2="4" stroke="#000000"/></svg>)"};
    std::mt19937 rng(71913);
    for (int format = 0; format < 3; ++format) {
        int failed = 0;
        for (int step = 0; step < 192; ++step) {
            CAPTURE(format, step);
            auto bytes = seeds[format];
            if (step) {
                auto index = rng() % bytes.size();
                switch (step % 4) {
                case 0:
                    bytes.truncate(index);
                    break;
                case 1:
                    bytes.remove(index, 1);
                    break;
                case 2:
                    bytes.insert(index, "-1.0e999");
                    break;
                default:
                    bytes[index] = char(rng() & 255);
                    break;
                }
            }
            DocumentService candidate;
            REQUIRE(candidate.load(snapshot)["ok"].toBool());
            bool success = false;
            try {
                auto file = format == 0   ? QJsonDocument::fromJson(bytes).object()
                            : format == 1 ? parseDxf(bytes, snapshot)
                                          : parseSvg(bytes, snapshot);
                success = candidate.load(file)["ok"].toBool();
            } catch (const Failure &) {
            }
            if (!step)
                REQUIRE(success);
            if (!success) {
                ++failed;
                REQUIRE(candidate.native() == snapshot);
            } else {
                DocumentService reopened;
                REQUIRE(reopened.load(candidate.native())["ok"].toBool());
                REQUIRE(reopened.native() == candidate.native());
            }
        }
        CHECK(failed > 50);
    }
}
