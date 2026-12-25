#include "render/canvas.h"
#include "io/native.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <iostream>

using namespace cad;

// Raster offscreen test. The interval ends at the finished QImage, before display composition.
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QTemporaryDir folder;
    for (int count : {10000, 100000}) {
        auto path = folder.filePath("grid.cad2d");
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return 1;
        auto object = DocumentService{}.native();
        object.remove("geometry");
        auto header = compact(object);
        header.chop(1);
        file.write(header + ",\"geometry\":[");
        int columns = count == 10000 ? 125 : 400;
        for (int i = 0; i < count; ++i) {
            int x = 2 * (i % columns), y = 2 * (i / columns);
            if (i)
                file.write(",");
            file.write(compact({{"id", identifier(i + 1)},
                                {"type", "line"},
                                {"start", Arr{x, y}},
                                {"end", Arr{x + 1, y + 1}}}));
        }
        file.write("]}");
        file.close();
        DocumentService service;
        QElapsedTimer timer;
        timer.start();
        if (!readDrawing(service, path)["ok"].toBool() ||
            int(service.model().entities().size()) != count)
            return 2;
        auto load = timer.elapsed();
        Canvas canvas(service);
        canvas.resize(1280, 800);
        canvas.fit();
        QImage output(canvas.size(), QImage::Format_ARGB32_Premultiplied);
        canvas.render(&output);
        auto first = timer.elapsed();
        QPointF at(640, 400);
        std::vector<double> times;
        QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::MiddleButton, Qt::MiddleButton,
                          Qt::NoModifier);
        QApplication::sendEvent(&canvas, &press);
        for (int i = 0; i < 24; i++) {
            timer.restart();
            if (i % 3 == 0) {
                QWheelEvent event(at, at, {}, QPoint(0, i % 6 == 0 ? 120 : -120), Qt::NoButton,
                                  Qt::NoModifier, Qt::NoScrollPhase, false);
                QApplication::sendEvent(&canvas, &event);
            } else {
                at += QPointF(i % 6 < 3 ? 10 : -10, 3);
                QMouseEvent event(QEvent::MouseMove, at, at, Qt::NoButton, Qt::MiddleButton,
                                  Qt::NoModifier);
                QApplication::sendEvent(&canvas, &event);
            }
            canvas.render(&output);
            times.push_back(timer.nsecsElapsed() / 1e6);
        }
        std::sort(times.begin(), times.end());
        std::cout << compact({{"entities", count},
                              {"loadMs", double(load)},
                              {"loadAndFirstRenderMs", double(first)},
                              {"medianRenderMs", .5 * (times[11] + times[12])},
                              {"p95RenderMs", times[22]}})
                         .constData()
                  << std::endl;
    }
}
