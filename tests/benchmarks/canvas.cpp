#include "render/canvas.h"
#include "io/native.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QSaveFile>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QWindow>
#include <algorithm>
#include <iostream>

using namespace cad;

class PaintCounter final : public QObject {
  public:
    int count = 0;
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::Paint)
            ++count;
        return false;
    }
};

// The native mode waits for Qt's window-system sync, not physical scanout.
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const bool interactive = app.arguments().contains("--interactive");
    const int samples = interactive ? 120 : 24;
    QByteArray rows;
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
        QImage output(canvas.size(), QImage::Format_ARGB32_Premultiplied);
        PaintCounter paints;
        canvas.installEventFilter(&paints);
        if (interactive) {
            if (app.platformName() == "offscreen" || app.platformName() == "minimal")
                return 3;
            canvas.show();
            while (!canvas.windowHandle()->isExposed() && timer.elapsed() < load + 10000)
                app.processEvents(QEventLoop::WaitForMoreEvents, 10);
            if (!canvas.windowHandle()->isExposed())
                return 4;
        }
        // A window manager may constrain the requested size to the available screen.
        canvas.fit();
        auto draw = [&] {
            if (interactive) {
                canvas.repaint();
                QGuiApplication::sync();
            } else
                canvas.render(&output);
        };
        draw();
        auto first = timer.elapsed();
        QPointF at(canvas.width() * .5, canvas.height() * .5);
        std::vector<double> times;
        QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::MiddleButton, Qt::MiddleButton,
                          Qt::NoModifier);
        QApplication::sendEvent(&canvas, &press);
        for (int i = 0; i < samples; i++) {
            int before = paints.count;
            timer.restart();
            if (i % 3 == 0) {
                QWheelEvent event(at, at, {}, QPoint(0, i % 6 == 0 ? 120 : -120), Qt::NoButton,
                                  Qt::NoModifier, Qt::NoScrollPhase, false);
                QApplication::sendEvent(&canvas, &event);
            } else {
                at += i % 6 < 3 ? QPointF(10, 3) : QPointF(-10, -3);
                QMouseEvent event(QEvent::MouseMove, at, at, Qt::NoButton, Qt::MiddleButton,
                                  Qt::NoModifier);
                QApplication::sendEvent(&canvas, &event);
            }
            draw();
            if (paints.count <= before)
                return 5;
            times.push_back(timer.nsecsElapsed() / 1e6);
        }
        std::sort(times.begin(), times.end());
        auto median = .5 * (times[samples / 2 - 1] + times[samples / 2]);
        auto p95 = times[(samples * 95 + 99) / 100 - 1];
        Obj report{{"entities", count},
                   {"samples", samples},
                   {"os", QSysInfo::prettyProductName()},
                   {"architecture", QSysInfo::currentCpuArchitecture()},
                   {"qt", qVersion()},
                   {"platform", app.platformName()},
                   {"devicePixelRatio", canvas.devicePixelRatioF()},
                   {"endpoint", interactive ? "repaint+QtSync" : "QImage"},
                   {"width", canvas.width()},
                   {"height", canvas.height()},
                   {"loadMs", double(load)},
                   {"loadAndFirstRenderMs", double(first)},
                   {"medianRenderMs", median},
                   {"medianFps", 1000.0 / median},
                   {"p95RenderMs", p95}};
        auto row = compact(report) + '\n';
        rows += row;
        if (interactive && qEnvironmentVariable("GITHUB_ACTIONS") == "true")
            std::cout << "::notice::";
        std::cout << row.constData() << std::flush;
    }
    int option = app.arguments().indexOf("--report");
    if (option >= 0) {
        QSaveFile file(app.arguments().value(option + 1));
        if (!file.open(QIODevice::WriteOnly) || file.write(rows) != rows.size() || !file.commit())
            return 6;
    }
}
