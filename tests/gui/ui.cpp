#include "automation/bridge.h"
#include "automation/endpoint.h"
#include "document/association.h"
#include "io/recovery.h"
#include "render/canvas.h"
#include "render/paint.h"
#include "ui/window.h"
#include "ui/workspace.h"
#include <QPlainTextEdit>
#include <QtTest>
#include <QtWidgets>
#include <future>
class Ui : public QObject {
    Q_OBJECT
  private slots:
    void drawings() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        cad::Workspace tabs(false);
        QVERIFY(tabs.openDrawing());
        tabs.show();
        QVERIFY(QTest::qWaitForWindowExposed(&tabs));
        auto first = tabs.drawing(0);
        auto input = first->findChild<QLineEdit *>("command.input");
        for (auto value : {"REC", "0,0", "100,50"}) {
            input->setText(value);
            QTest::keyClick(input, Qt::Key_Return);
        }
        QVERIFY(tabs.tabText(0).contains('*'));
        auto path = dir.filePath("板 & Ø20.cad2d");
        QVERIFY(first->saveFile(path, false));
        QVERIFY(!tabs.tabText(0).contains('*'));
        QVERIFY(tabs.tabText(0).contains("Ø20"));
        auto list = first->findChild<QListWidget *>("entities.list");
        list->setCurrentRow(0);
        QCoreApplication::processEvents();
        first->findChild<QAction *>("edit.copy")->trigger();
        first->findChild<QPushButton *>("connection.start")->click();
        QVERIFY(first->findChild<QPushButton *>("connection.copy")->isEnabled());
        first->findChild<QAction *>("file.new")->trigger();
        QCOMPARE(tabs.count(), 2);
        QVERIFY(!first->findChild<QPushButton *>("connection.copy")->isEnabled());
        auto next = tabs.drawing(1);
        next->findChild<QAction *>("edit.pasteOriginal")->trigger();
        auto dest = next->findChild<QListWidget *>("entities.list");
        QCOMPARE(dest->count(), 1);
        QVERIFY(next->saveFile(dir.filePath("part.cad2d"), true));
        QVERIFY(next->filePath().isEmpty());
        QVERIFY(next->isWindowModified());
        next->findChild<QAction *>("history.undo")->trigger();
        QCOMPARE(dest->count(), 0);
        QCOMPARE(list->count(), 1);
        QVERIFY(tabs.openDrawing(path));
        QCOMPARE(tabs.count(), 2);
        QCOMPARE(tabs.currentIndex(), 0);
        QVERIFY(tabs.openDrawing(path, true));
        QCOMPARE(tabs.count(), 3);
        auto copy = tabs.drawing(2);
        QVERIFY(copy->isWindowModified());
        QVERIFY(copy->filePath().isEmpty());
        auto fork = dir.filePath("fork.cad2d");
        QVERIFY(copy->saveFile(fork, false));
        auto uuid = [](QString path) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly))
                return QString{};
            return QJsonDocument::fromJson(f.readAll()).object()["documentId"].toString();
        };
        QVERIFY(!uuid(path).isEmpty());
        QVERIFY(!uuid(fork).isEmpty());
        QVERIFY(uuid(path) != uuid(fork));
        copy->findChild<QAction *>("file.close")->trigger();
        QCOMPARE(tabs.count(), 2);
        QVERIFY(!tabs.openDrawing(dir.filePath("missing.cad2d")));
        QCOMPARE(tabs.count(), 2);
        QCOMPARE(list->count(), 1);
        QVERIFY(tabs.close());
    }
    void accessibleControls() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        auto list = w.findChild<QListWidget *>("entities.list");
        auto help = w.findChild<QPlainTextEdit *>("automation.instructions");
        auto props = w.findChild<QPlainTextEdit *>("properties");
        for (QWidget *widget :
             QList<QWidget *>{input, list, help, props, w.findChild<QWidget *>("connection.start"),
                              w.findChild<QWidget *>("connection.stop")}) {
            QVERIFY(widget);
            auto control = QAccessible::queryAccessibleInterface(widget);
            QVERIFY(control && control->isValid());
            QVERIFY(!control->text(QAccessible::Name).isEmpty());
            QCOMPARE(control->text(QAccessible::Name), widget->accessibleName());
        }
        QVERIFY(help->isReadOnly());
        QVERIFY(help->isVisibleTo(&w));
        auto guide = QAccessible::queryAccessibleInterface(help)->textInterface();
        QVERIFY(guide);
        QCOMPARE(guide->text(0, guide->characterCount()), cad::guide());
        auto enter = w.findChild<QPushButton *>("command.enter");
        auto cancel = w.findChild<QPushButton *>("command.cancel");
        QVERIFY(enter && cancel);
        auto press = [&](QPushButton *button) {
            auto action = QAccessible::queryAccessibleInterface(button)->actionInterface();
            QVERIFY(action);
            action->doAction(QAccessibleActionInterface::pressAction());
        };
        input->setText("REC");
        press(enter);
        QTRY_VERIFY(input->text().isEmpty());
        input->setText("0,0");
        press(enter);
        QTRY_VERIFY(input->text().isEmpty());
        input->setText("100,50");
        press(cancel);
        QTRY_VERIFY(input->text().isEmpty());
        QCOMPARE(list->count(), 0);
        auto command = QAccessible::queryAccessibleInterface(input);
        QCOMPARE(command->role(), QAccessible::EditableText);
        QVERIFY(command->editableTextInterface());
        for (QString step : {"L", "0,0", "10,0"}) {
            command->editableTextInterface()->replaceText(0, input->text().size(), step);
            QTest::keyClick(input, Qt::Key_Return);
        }
        QCOMPARE(list->count(), 1);
        auto filter = w.findChild<QLineEdit *>("entities.filter");
        auto selectFirst = w.findChild<QPushButton *>("entities.first");
        auto copy = w.findChild<QPushButton *>("properties.copy");
        QVERIFY(filter && selectFirst && copy);
        for (auto expr : {"type=LINE", "layer=0", "color=#e6f3ff", "linetype=continuous"}) {
            filter->setText(expr);
            QCOMPARE(list->count(), 1);
        }
        filter->setText("type=lin");
        QCOMPARE(list->count(), 0);
        filter->setText("e2");
        QVERIFY(!selectFirst->isEnabled() && !copy->isEnabled());
        filter->setText("e1");
        press(selectFirst);
        QTRY_VERIFY(props->toPlainText().contains("e1"));
        QVERIFY(copy->isEnabled());
        press(copy);
        QTRY_COMPARE(QApplication::clipboard()->text(), props->toPlainText());
        press(w.findChild<QPushButton *>("guide.copy"));
        QTRY_COMPARE(QApplication::clipboard()->text(), cad::guide());
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QTest::keyClick(&w, Qt::Key_F1);
        QTRY_VERIFY(help->toPlainText().contains("Select an entity"));
        auto sketch = w.findChild<QAction *>("inspect.component");
        QVERIFY(sketch);
        sketch->trigger();
        QVERIFY(help->toPlainText().contains("4 degrees of freedom"));
        QVERIFY(help->toPlainText().contains("Root e1"));
        w.findChild<QAction *>("inspect.topology")->trigger();
        QVERIFY(help->toPlainText().contains("open"));
        QVERIFY(help->toPlainText().contains("2 free ends"));
        auto contents = QAccessible::queryAccessibleInterface(help)->textInterface();
        QVERIFY(contents);
        QVERIFY(contents->text(0, contents->characterCount()).contains("e1"));
    }
    void draftingShortcuts() {
        cad::Window w;
        auto action = w.findChild<QAction *>("draw.rectangle");
        QVERIFY(action);
        auto modify = w.findChild<QToolBar *>("tools.modify");
        QVERIFY(modify && modify->isHidden());
        modify->toggleViewAction()->trigger();
        QVERIFY(!modify->isHidden());
        QVERIFY(modify->findChild<QWidget *>("tool.modify.trim"));
        QTimer::singleShot(0, &w, [&] {
            auto panel = w.findChild<QDialog *>("shortcuts.editor");
            QTimer::singleShot(3000, panel, &QDialog::reject);
            auto tools = panel->findChild<QComboBox *>("shortcuts.command");
            auto key = panel->findChild<QKeySequenceEdit *>("shortcuts.key");
            auto ok = panel->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
            tools->setCurrentIndex(tools->findData("draw.rectangle"));
            for (QKeySequence bad : {QKeySequence(Qt::Key_A), QKeySequence(Qt::Key_F3),
                                     QKeySequence("Ctrl+Shift+E")}) {
                key->setKeySequence(bad);
                ok->click();
                QVERIFY(panel->isVisible());
                QVERIFY(action->shortcut().isEmpty());
            }
            key->setKeySequence(QKeySequence(Qt::Key_F7));
            ok->click();
        });
        w.findChild<QAction *>("shortcuts.edit")->trigger();
        QCOMPARE(action->shortcut(), QKeySequence(Qt::Key_F7));
    }
    void trackpadNavigation() {
        using namespace cad;
        DocumentService service;
        Canvas c(service);
        c.changed = [] {};
        c.resize(640, 480);
        auto initial = c.state();
        auto center = [&] { return point(c.state()["center"]); };
        QPointF pos(400, 200);
        auto scroll = [&](Qt::ScrollPhase phase, QPoint delta) {
            QWheelEvent event(pos, pos, delta, {}, Qt::NoButton, Qt::NoModifier, phase, false);
            QApplication::sendEvent(&c, &event);
            QVERIFY(event.isAccepted());
        };
        scroll(Qt::ScrollBegin, {});
        scroll(Qt::ScrollUpdate, {12, 4});
        scroll(Qt::ScrollUpdate, {8, 12});
        scroll(Qt::ScrollEnd, {});
        QCOMPARE(center().x, 35.);
        QCOMPARE(center().y, 34.);
        QCOMPARE(c.state()["pixelsPerMm"], initial["pixelsPerMm"]);
        auto gesture = [&](Qt::NativeGestureType type, double factor) {
            QNativeGestureEvent event(type, QPointingDevice::primaryPointingDevice(), 2, pos, pos,
                                      pos, factor, {});
            QApplication::sendEvent(&c, &event);
            QVERIFY(event.isAccepted());
        };
        gesture(Qt::BeginNativeGesture, 0);
        gesture(Qt::ZoomNativeGesture, .25);
        gesture(Qt::ZoomNativeGesture, .2);
        gesture(Qt::EndNativeGesture, 0);
        QCOMPARE(c.state()["pixelsPerMm"].toDouble(), 6.);
        QCOMPARE(center().x + 80. / 6, 55.);
        QCOMPARE(center().y + 40. / 6, 44.);
        c.previousView();
        QCOMPARE(center().x, 35.);
        c.previousView();
        QCOMPARE(c.state()["center"], initial["center"]);
        QTest::keyClick(&c, Qt::Key_Right);
        QCOMPARE(center().x, 52.);
        QTest::keyClick(&c, Qt::Key_Plus);
        QCOMPARE(c.state()["pixelsPerMm"].toDouble(), 4.8);
        QTest::keyClick(&c, Qt::Key_Minus);
        QCOMPARE(c.state()["pixelsPerMm"].toDouble(), 4.);
        QCOMPARE(service.model().revision(), 0);
        Window w;
        auto canvas = static_cast<Canvas *>(w.findChild<QWidget *>("canvas"));
        w.findChild<QAction *>("view.light")->trigger();
        QVERIFY(canvas->background.lightness() > 200);
        w.findChild<QAction *>("view.weights")->trigger();
        QVERIFY(canvas->state()["trueLineweights"].toBool());
        Layer layer;
        layer.lineweight = .5;
        ScreenStyle light{canvas->background, 12};
        auto pen = layerPen(layer, 0, false, light);
        QCOMPARE(pen.color(), QColor(Qt::black));
        QCOMPARE(pen.widthF(), 6.);
        QCOMPARE(layerPen(layer, 2, false, light), layerPen(layer, 2, false));
        w.findChild<QAction *>("view.dark")->trigger();
        QCOMPARE(canvas->state()["canvasColor"].toString(), QString("#14202c"));
        QVERIFY(!w.isWindowModified());
    }
    void viewportHistory() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto line = w.findChild<QLineEdit *>("command.input");
        auto c = w.findChild<QWidget *>("canvas");
        auto status = w.findChild<QLabel *>("view.coordinates");
        line->setFocus();
        for (auto t : {"L", "0,0", "20,20"}) {
            line->setText(t);
            QTest::keyClick(line, Qt::Key_Return);
        }
        line->setText("draft");
        QTest::keyClick(line, Qt::Key_Up);
        QCOMPARE(line->text(), "20,20");
        QTest::keyClick(line, Qt::Key_Down);
        QCOMPARE(line->text(), "draft");
        auto constraints = w.findChild<QAction *>("view.constraints");
        QVERIFY(constraints && !constraints->isChecked());
        constraints->trigger();
        QVERIFY(constraints->isChecked());
        auto original = status->text();
        w.findChild<QAction *>("view.zoomWindow")->trigger();
        auto middle = c->rect().center();
        QTest::mousePress(c, Qt::LeftButton, {}, middle - QPoint(60, 60));
        QTest::mouseRelease(c, Qt::LeftButton, {}, middle + QPoint(60, 60));
        QVERIFY(original != status->text());
        w.findChild<QAction *>("view.previous")->trigger();
        QVERIFY(status->text().endsWith("4 px/mm"));
        QCOMPARE(w.findChild<QListWidget *>("entities.list")->count(), 1);
    }
    void selectionAndGrips() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        auto list = w.findChild<QListWidget *>("entities.list");
        auto props = w.findChild<QPlainTextEdit *>("properties");
        auto c = w.findChild<QWidget *>("canvas");
        auto enter = [&](QString text) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        };
        for (auto text : {"L", "20,30", "60,30", "C", "40,30", "3"})
            enter(text);
        auto at = [&](int x, int y) { return QPoint(c->width() / 2 + x, c->height() / 2 + y); };
        auto drag = [&](QPoint a, QPoint b) {
            QTest::mousePress(c, Qt::LeftButton, {}, a);
            QTest::mouseMove(c, b);
            QTest::mouseRelease(c, Qt::LeftButton, {}, b);
        };
        drag(at(-30, -30), at(30, 30));
        QCOMPARE(list->selectedItems().size(), 1);
        QVERIFY(props->toPlainText().contains("circle"));
        drag(at(30, 30), at(-30, -30));
        QCOMPARE(list->selectedItems().size(), 2);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(-60, 0));
        QCOMPARE(list->selectedItems().size(), 1);
        drag(at(-80, 0), at(-80, 40));
        auto args = QJsonDocument::fromJson(props->toPlainText().toUtf8()).object();
        QVERIFY(std::abs(args["start"].toArray().last().toDouble() - 20) < .2);
        w.findChild<QAction *>("history.undo")->trigger();
        list->setCurrentRow(0);
        QTRY_VERIFY(props->toPlainText().contains("30"));
        enter("P");
        w.findChild<QAction *>("override.midpoint")->trigger();
        QTest::mouseClick(c, Qt::LeftButton, {}, at(3, 2));
        list->setCurrentRow(2);
        QTRY_COMPARE(
            QJsonDocument::fromJson(props->toPlainText().toUtf8()).object()["position"].toArray(),
            (cad::Arr{40, 30}));
    }
    void localCoordinates() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        auto props = w.findChild<QPlainTextEdit *>("properties");
        QTimer::singleShot(0, &w, [&] {
            auto d = w.findChild<QDialog *>("palette");
            d->findChild<QPushButton *>("palette.apply")->click();
            if (d->isVisible())
                d->reject();
        });
        w.findChild<QAction *>("ucs.define")->trigger();
        for (auto text : {"L", "0,0", "@5<0"}) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        }
        w.findChild<QListWidget *>("entities.list")->setCurrentRow(0);
        QTRY_COMPARE(
            QJsonDocument::fromJson(props->toPlainText().toUtf8()).object()["end"].toArray(),
            (cad::Arr{10, 25}));
    }
    void keyboardLookup() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        for (auto text : {"L", "0,0", "10,0"}) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        }
        QTimer::singleShot(0, &w, [&] {
            auto d = w.findChild<QDialog *>("palette");
            d->findChild<QLineEdit *>("palette.entity")->setText("e1");
            d->findChild<QLineEdit *>("palette.columns")->setText("210");
            d->findChild<QLineEdit *>("palette.rows")->setText("1");
            d->findChild<QPushButton *>("palette.apply")->click();
            if (d->isVisible())
                d->reject();
        });
        w.findChild<QAction *>("modify.array")->trigger();
        auto list = w.findChild<QListWidget *>("entities.list");
        QCOMPARE(list->count(), 200);
        auto search = w.findChild<QLineEdit *>("entities.filter");
        auto accessible = QAccessible::queryAccessibleInterface(search);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::EditableText);
        QVERIFY(!accessible->text(QAccessible::Name).isEmpty());
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QTest::keyClick(&w, Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(search->hasFocus());
        QTest::keyClicks(search, "e210");
        QCOMPARE(list->count(), 1);
        QTest::keyClick(search, Qt::Key_Return);
        auto props = w.findChild<QPlainTextEdit *>("properties");
        QTRY_VERIFY(props->toPlainText().contains("e210"));
        search->setText("e1");
        QCOMPARE(list->count(), 1);
    }
    void editSelection() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        for (auto text : {"L", "0,0", "10,0", "C", "50,20", "4"}) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        }
        auto list = w.findChild<QListWidget *>("entities.list");
        auto properties = w.findChild<QPlainTextEdit *>("properties");
        QCOMPARE(list->count(), 2);
        list->selectAll();
        QTRY_VERIFY(properties->toPlainText().contains("Mixed"));
        QTimer::singleShot(0, &w, [&] {
            if (auto d = w.findChild<QInputDialog *>()) {
                d->setTextValue("6,2");
                d->accept();
            }
        });
        w.findChild<QPushButton *>("modify.move")->click();
        auto point = [&](int row, QString key, double expected) {
            list->setCurrentRow(row, QItemSelectionModel::ClearAndSelect);
            QTRY_COMPARE(QJsonDocument::fromJson(properties->toPlainText().toUtf8())
                             .object()[key]
                             .toArray()
                             .first()
                             .toDouble(-99),
                         expected);
        };
        point(0, "start", 6);
        point(1, "center", 56);
        w.findChild<QAction *>("history.undo")->trigger();
        point(0, "start", 0);
        point(1, "center", 50);
    }
    void sectionRendering() {
        using namespace cad;
        std::vector<Entity> parts{{1, Rectangle{{0, 0}, {100, 50}}}, {2, Circle{{50, 25}, 10}}};
        Annotation fill;
        fill.type = "hatch";
        fill.text = "solid";
        fill.source = 1;
        fill.holes = {2};
        auto paint = [&]() {
            QVERIFY(updateAnnotation(fill, [&](int id) { return byId(parts, id); }));
            QVERIFY(std::abs(fill.value - 5000 + 100 * std::numbers::pi) < 1e-8);
            QImage image(220, 120, QImage::Format_ARGB32);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            paintEntity(painter, Document(parts), {10, fill}, 2, {10, 110});
            painter.end();
            QCOMPARE(qAlpha(image.pixel(110, 60)), 0);
            QCOMPARE(qAlpha(image.pixel(129, 60)), 0);
            QCOMPARE(qAlpha(image.pixel(131, 60)), 255);
            QCOMPARE(qAlpha(image.pixel(5, 60)), 0);
        };
        paint();
        parts[0].shape = Line{{0, 0}, {100, 0}};
        parts.push_back({3, Line{{0, 50}, {100, 50}}});
        parts.push_back({4, Line{{0, 0}, {0, 50}}});
        parts.push_back({5, Line{{100, 50}, {100, 0}}});
        fill.boundary = {3, 4, 5};
        paint();
    }
    void snapScales() {
        using namespace cad;
        DocumentService d;
        Session s{true, true};
        Canvas c(d);
        c.resize(640, 480);
        c.changed = [] {};
        bool accepted = false;
        c.submit = [&](Obj step) {
            step["api"] = 1;
            step["baseRev"] = d.model().revision();
            step["doc"] = "d1";
            step["mode"] = "commit";
            step["requestId"] = uuid();
            return accepted = d.call(s, "cad_execute", step)["ok"].toBool();
        };
        c.begin("draw.rectangle");
        c.enter("0,0");
        c.enter("@10cm,50mm");
        QVERIFY(accepted);
        auto rect = std::get<Rectangle>(d.model().entities().front().shape);
        QCOMPARE(rect.area(), 5000.);
        QCOMPARE(rect.length(), 300.);
        QCOMPARE(rect.low.x, 0.);
        QCOMPARE(rect.low.y, 0.);
        QCOMPARE(rect.high.x, 100.);
        QCOMPARE(rect.high.y, 50.);
        for (auto text : {"C", "50,25", "10", "L", "20,10", "60,10", "L", "35,5", "35,15", "A",
                          "10,25", "30,25", "30,30"})
            c.enter(text);
        QCOMPARE(d.model().entities().size(), size_t(5));
        for (double scale : {2., 8., 64.}) {
            auto pick = [&](QString mode, Point target) {
                c.recall({target.x, target.y, scale});
                c.begin("draw.line");
                c.enter("60,45");
                c.overrideMode = mode;
                QTest::mouseClick(&c, Qt::LeftButton, {}, QPoint(322, 243));
                QVERIFY(accepted);
                auto p = std::get<Line>(d.model().entities().back().shape).end;
                QVERIFY2((p - target).norm() < 1e-8, qPrintable(mode));
            };
            pick("Midpoint", {40, 10});
            pick("Intersection", {35, 10});
            pick("Center", {50, 25});
            pick("Center", {10, 25});
            pick("Tangent", {60, 25});
            c.snap = false;
            c.recall({60, 25, scale});
            c.begin("draw.point");
            QTest::mouseClick(&c, Qt::LeftButton, {}, QPoint(322, 243));
            QVERIFY(accepted);
            auto v = std::get<Node>(d.model().entities().back().shape).position;
            QCOMPARE(v.x, 60 + 2 / scale);
            QCOMPARE(v.y, 25 - 3 / scale);
            c.snap = true;
        }
    }
    void displayList() {
        using namespace cad;
        DocumentService d;
        Session user{true, true};
        Canvas canvas(d);
        canvas.resize(640, 480);
        canvas.changed = [] {};
        auto render = [&] {
            QImage frame(canvas.size(), QImage::Format_ARGB32_Premultiplied);
            frame.fill(Qt::transparent);
            canvas.render(&frame);
            return frame;
        };
        auto fresh = [&](std::array<double, 3> camera) {
            Canvas other(d);
            other.resize(canvas.size());
            other.changed = [] {};
            other.recall(camera);
            QImage frame(canvas.size(), QImage::Format_ARGB32_Premultiplied);
            frame.fill(Qt::transparent);
            other.render(&frame);
            return frame;
        };
        auto apply = [&](QString name, Obj args) {
            return d
                .call(user, "cad_execute",
                      {{"api", 1},
                       {"doc", d.doc()},
                       {"mode", "commit"},
                       {"baseRev", d.model().revision()},
                       {"requestId", uuid()},
                       {"command", name},
                       {"args", args}})["ok"]
                .toBool();
        };
        auto blank = d.native();
        auto empty = render();
        QVERIFY(apply("layer.set", {{"name", "A"}, {"visible", true}, {"locked", false}}));
        auto style = schema("layer.style")["example"].toObject()["args"].toObject();
        style["name"] = "A";
        style["color"] = "#ee4400";
        style["frozen"] = false;
        QVERIFY(apply("layer.style", style));
        QVERIFY(apply("draw.line", {{"start", Arr{0, 15}}, {"end", Arr{60, 45}}}));
        auto original = render();
        QVERIFY(original != empty);
        QVERIFY(apply("draw.line", {{"start", Arr{0, 15}}, {"end", Arr{60, 45}}, {"layer", "A"}}));
        auto layered = render();
        QVERIFY(original != layered);
        // Compare the compact path with the per-entity constraint overlay traversal.
        canvas.showConstraints = true;
        QCOMPARE(render(), layered);
        canvas.showConstraints = false;
        canvas.selection.insert("e1");
        QVERIFY(render() != layered);
        canvas.selection.clear();
        QCOMPARE(render(), layered);
        QVERIFY(apply("layer.set", {{"name", "A"}, {"visible", false}, {"locked", false}}));
        QCOMPARE(render(), original);
        QVERIFY(apply("draw.circle", {{"center", Arr{200, 30}}, {"radius", 10}}));
        auto file = d.native();
        for (auto camera :
             {std::array<double, 3>{55, 32, 4}, {160, 40, 4}, {220, 55, 2}, {205, 30, 11}}) {
            canvas.recall(camera);
            QCOMPARE(render(), fresh(camera));
        }
        canvas.recall({40, 30, 4});
        QVERIFY(d.load(blank)["ok"].toBool());
        QCOMPARE(render(), empty);
        QVERIFY(d.load(file)["ok"].toBool());
        QCOMPARE(render(), original);
    }
    void layerSnaps() {
        using namespace cad;
        for (int state = 0; state < 4; ++state) {
            DocumentService d;
            Session s{true, true};
            Canvas c(d);
            c.resize(640, 480);
            c.changed = [] {};
            auto execute = [&](Obj step) {
                step["api"] = 1;
                step["doc"] = "d1";
                step["mode"] = "commit";
                step["requestId"] = uuid();
                step["baseRev"] = d.model().revision();
                return d.call(s, "cad_execute", step)["ok"].toBool();
            };
            c.submit = execute;
            auto apply = [&](QString command, Obj args) {
                return execute({{"command", command}, {"args", args}});
            };
            QVERIFY(
                apply("layer.set", {{"name", "Ref"}, {"visible", state != 1}, {"locked", false}}));
            QVERIFY(
                apply("draw.line", {{"layer", "Ref"}, {"start", Arr{0, 0}}, {"end", Arr{40, 0}}}));
            auto style = schema("layer.style")["example"].toObject()["args"].toObject();
            style["name"] = "Ref";
            style["frozen"] = state == 2;
            style["printable"] = false;
            QVERIFY(apply("layer.style", style));
            if (state == 3) {
                QVERIFY(apply("layer.set", {{"name", "Ref"}, {"visible", true}, {"locked", true}}));
                QVERIFY(!apply("modify.length", {{"entity", "e1"}, {"length", 100}}));
            }
            c.recall({20, 0, 8});
            c.begin("draw.point");
            c.overrideMode = "Midpoint";
            QTest::mouseClick(&c, Qt::LeftButton, {}, QPoint(322, 243));
            QCOMPARE(d.model().entities().size(), size_t(2));
            auto p = std::get<Node>(d.model().entities().back().shape).position;
            bool visible = state == 0 || state == 3;
            QCOMPARE(p.x, visible ? 20. : 20.25);
            QCOMPARE(p.y, visible ? 0. : -.375);
        }
    }
    void crashRecovery() {
        using namespace cad;
        const char *variable = "COMMONSCAD_TEST_SNAPSHOT";
        auto path = qEnvironmentVariable(variable);
        if (!path.isEmpty()) {
            DocumentService d;
            Session owner{true, true};
            auto line = schema("draw.line")["example"].toObject();
            line["api"] = 1;
            line["doc"] = "d1";
            line["mode"] = "commit";
            line["baseRev"] = 0;
            line["requestId"] = "sample";
            QVERIFY(d.call(owner, "cad_execute", line)["ok"].toBool());
            Recovery snapshots(path);
            QVERIFY(snapshots.checkpoint(d));
            QFile ready(QDir(path).filePath("ready"));
            QVERIFY(ready.open(QIODevice::WriteOnly));
            ready.close();
            QTest::qWait(30000);
            return;
        }
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(variable, dir.path());
        child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(),
                    {"-platform", "offscreen", "crashRecovery"});
        QVERIFY(child.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(dir.filePath("ready")), 10000);
        Recovery snapshots(dir.path());
        QVERIFY(snapshots.available().empty());
        child.kill();
        QVERIFY(child.waitForFinished());
        auto files = snapshots.available();
        QCOMPARE(files.size(), 1);
        DocumentService restored;
        QVERIFY(snapshots.restore(restored, files.front())["ok"].toBool());
        QVERIFY(restored.model().dirty());
        QCOMPARE(restored.model().entities().size(), size_t(1));
        QCOMPARE(std::get<Line>(restored.model().entities().front().shape).length(), 50.);
        snapshots.clear();
        QVERIFY(snapshots.available().empty());
    }
    void precisionPicks() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        auto viewport = w.findChild<QWidget *>("canvas");
        auto enter = [&](QString text) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        };
        for (auto text : {"L", "20,30", "60,30", "L", "35,10", "35,50", "C", "55,14", "6"})
            enter(text);
        auto list = w.findChild<QListWidget *>("entities.list");
        auto properties = w.findChild<QPlainTextEdit *>("properties");
        auto pick = [&](int x, int y, double u, double v) {
            enter("P");
            QTest::mouseClick(viewport, Qt::LeftButton, {},
                              QPoint(viewport->width() / 2 + x, viewport->height() / 2 + y));
            list->setCurrentRow(list->count() - 1);
            QTRY_COMPARE(QJsonDocument::fromJson(properties->toPlainText().toUtf8())
                             .object()["position"]
                             .toArray(),
                         (cad::Arr{u, v}));
        };
        pick(3, 2, 40, 30);
        pick(-18, 3, 35, 30);
        pick(64, 66, 55, 14);
        w.findChild<QAction *>("snap.toggle")->trigger();
        w.findChild<QAction *>("snap.grid")->trigger();
        pick(35, 37, 50, 20);
    }
    void paperAndOffsets() {
        cad::Window w;
        w.show();
        auto open = [&](QString id, std::function<void(QDialog *)> inspect) {
            QTimer::singleShot(0, &w, [&w, inspect] {
                auto dialog = w.findChild<QDialog *>("palette");
                QVERIFY(dialog);
                QTimer::singleShot(4000, dialog, &QDialog::reject);
                inspect(dialog);
            });
            w.findChild<QAction *>(id)->trigger();
        };
        open("layout.define", [](QDialog *panel) {
            auto paper = panel->findChild<QComboBox *>("palette.paperFormat");
            QVERIFY(paper && paper->count() == 17);
            paper->activated(paper->findText("A3 landscape"));
            QCOMPARE(panel->findChild<QLineEdit *>("palette.paper")->text(), "[420,297]");
            QTimer::singleShot(0, panel, [=] {
                auto editor = panel->findChild<QDialog *>("viewports.editor");
                QVERIFY(editor);
                QTimer::singleShot(2000, editor, &QDialog::reject);
                editor->findChild<QPushButton *>("viewports.add")->click();
                auto tabs = editor->findChild<QTabWidget *>("viewports.tabs");
                QCOMPARE(tabs->count(), 2);
                auto page = tabs->currentWidget();
                page->findChild<QLineEdit *>("viewport.cornerX")->setText("300");
                auto scale = page->findChild<QLineEdit *>("viewport.scale");
                auto ok = editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                scale->setText("-2");
                ok->click();
                QVERIFY(editor->isVisible());
                scale->setText("0.2");
                ok->click();
            });
            panel->findChild<QPushButton *>("palette.viewports")->click();
            QVERIFY(panel->findChild<QLabel *>("palette.result")->text().contains("Validated"));
            panel->findChild<QPushButton *>("palette.apply")->click();
        });
        open("layout.define", [](QDialog *panel) {
            auto picker = panel->findChild<QComboBox *>("palette.sheets");
            QVERIFY(picker && picker->count() == 2);
            picker->activated(1);
            auto data = QJsonDocument::fromJson(
                            panel->findChild<QLineEdit *>("palette.views")->text().toUtf8())
                            .array();
            QCOMPARE(data.size(), 2);
            QCOMPARE(data.last().toObject()["scale"].toDouble(), .2);
            panel->reject();
        });
        auto input = w.findChild<QLineEdit *>("command.input");
        for (auto text : {"P", "2,2", "P", "0,0"}) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        }
        auto list = w.findChild<QListWidget *>("entities.list");
        QCOMPARE(list->count(), 2);
        list->selectAll();
        open("constraint.link", [](QDialog *panel) {
            QTimer::singleShot(0, panel, [=] {
                auto editor = panel->findChild<QDialog *>("offsets.editor");
                QVERIFY(editor);
                QTimer::singleShot(2000, editor, &QDialog::reject);
                auto ok = editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                auto x = editor->findChild<QLineEdit *>("offset.distanceX");
                x->setText("wrong");
                ok->click();
                QVERIFY(editor->isVisible());
                x->setText("12");
                editor->findChild<QLineEdit *>("offset.distanceY")->setText("-4");
                ok->click();
            });
            panel->findChild<QPushButton *>("palette.offsets")->click();
            auto feedback = panel->findChild<QLabel *>("palette.result")->text();
            QVERIFY2(feedback.contains("Validated"), qPrintable(feedback));
            panel->findChild<QPushButton *>("palette.apply")->click();
        });
        list->setCurrentRow(0, QItemSelectionModel::ClearAndSelect);
        auto props = w.findChild<QPlainTextEdit *>("properties");
        QTRY_VERIFY(props->toPlainText().contains("-4"));
        w.findChild<QAction *>("history.undo")->trigger();
        QTRY_VERIFY(!props->toPlainText().contains("-4"));
    }
    void limitFormatting() {
        cad::Annotation mark;
        mark.value = 20;
        mark.type = "diameter";
        mark.plus = .025;
        mark.minus = .05;
        mark.precision = 1;
        mark.comma = mark.limits = true;
        mark.prefix = "2x ";
        mark.suffix = " ref.";
        QCOMPARE(cad::dimensionText(mark), QStringLiteral("2x Ø20,025 / 19,95 ref."));
        mark.overrideText = "REF.";
        QCOMPARE(cad::dimensionText(mark), "REF. [OVR]");
    }
    void stylesAndChains() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto line = w.findChild<QLineEdit *>("command.input");
        for (auto value : {"PL", "0,0", "10,0", "20,10", "close"}) {
            line->setText(value);
            QTest::keyClick(line, Qt::Key_Return);
        }
        auto list = w.findChild<QListWidget *>("entities.list");
        QCOMPARE(list->count(), 1);
        QTimer::singleShot(0, &w, [&] {
            auto panel = w.findChild<QDialog *>("palette");
            QTimer::singleShot(3000, panel, &QDialog::reject);
            QTimer::singleShot(0, panel, [&] {
                auto editor = w.findChild<QDialog *>("style.editor");
                QVERIFY(editor);
                QTimer::singleShot(2000, editor, &QDialog::reject);
                auto precision = editor->findChild<QLineEdit *>("style.precision");
                auto ok = editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                precision->setText("20");
                ok->click();
                QVERIFY(editor->isVisible());
                precision->setText("2");
                editor->findChild<QLineEdit *>("style.plus")->setText("0.05");
                ok->click();
            });
            auto presets = panel->findChild<QComboBox *>("palette.styleTemplate");
            QVERIFY(presets && presets->count() == 3);
            presets->activated(2);
            QVERIFY(panel->findChild<QLineEdit *>("palette.style")->text().contains("alternate"));
            presets->activated(1);
            QVERIFY(panel->findChild<QLineEdit *>("palette.style")->text().contains("comma"));
            panel->findChild<QPushButton *>("palette.editStyle")->click();
            QVERIFY(panel->findChild<QLineEdit *>("palette.style")->text().contains("0.05"));
            panel->findChild<QPushButton *>("palette.apply")->click();
        });
        w.findChild<QAction *>("style.define")->trigger();
        list->setCurrentRow(0);
        QTimer::singleShot(0, &w, [&] {
            auto panel = w.findChild<QDialog *>("palette");
            QTimer::singleShot(3000, panel, &QDialog::reject);
            auto styles = panel->findChild<QComboBox *>("palette.styles");
            QVERIFY(styles && styles->count() == 2);
            styles->setCurrentIndex(1);
            styles->activated(1);
            auto pair = panel->findChild<QComboBox *>("palette.chain");
            QVERIFY(pair && pair->count() == 3);
            pair->setCurrentIndex(2);
            pair->activated(2);
            QCOMPARE(panel->findChild<QLineEdit *>("palette.vertex")->text(), "2");
            QCOMPARE(list->count(), 1);
            QVERIFY(!panel->findChild<QLabel *>("palette.preview")->pixmap().isNull());
            panel->findChild<QPushButton *>("palette.apply")->click();
        });
        w.findChild<QAction *>("annotate.dimension.baseline")->trigger();
        QCOMPARE(list->count(), 2);
        w.findChild<QAction *>("history.undo")->trigger();
        QCOMPARE(list->count(), 1);
    }
    void palette() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        for (auto text : {"PL", "0,0", "@20,0", "@0,10", "close"}) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        }
        auto list = w.findChild<QListWidget *>("entities.list");
        QCOMPARE(list->count(), 1);
        QTimer::singleShot(0, &w, [&] {
            auto dialog = w.findChild<QDialog *>("palette");
            if (!dialog)
                return;
            auto search = dialog->findChild<QLineEdit *>("palette.search");
            search->setText("draw.slot");
            QTest::keyClick(search, Qt::Key_Return);
            QVERIFY(dialog->isVisible());
            QCOMPARE(list->count(), 1);
            auto width = dialog->findChild<QLineEdit *>("palette.width");
            if (!width) {
                dialog->reject();
                return;
            }
            width->setText("0");
            dialog->findChild<QPushButton *>("palette.validate")->click();
            auto error = dialog->findChild<QLabel *>("palette.result")->text();
            width->setText("4");
            dialog->findChild<QPushButton *>("palette.validate")->click();
            QVERIFY(!dialog->findChild<QLabel *>("palette.preview")->pixmap().isNull());
            QCOMPARE(list->count(), 1);
            dialog->findChild<QPushButton *>("palette.apply")->click();
            QVERIFY2(error.contains("DEGENERATE_GEOMETRY"), qPrintable(error));
        });
        QTimer::singleShot(2000, &w, [&] {
            if (auto d = w.findChild<QDialog *>("palette"))
                d->reject();
        });
        QTest::keyClick(&w, Qt::Key_K, Qt::ControlModifier);
        QCOMPARE(list->count(), 2);
        QVERIFY(list->item(1)->text().contains("polyline"));
    }
    void plate() {
        cad::Window w;
        w.resize(1360, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        for (auto value : {"REC", "0,0", "100,60", "C", "10,10", "3", "C", "90,10", "3", "C",
                           "90,50", "3", "C", "10,50", "3"}) {
            input->setText(value);
            QTest::keyClick(input, Qt::Key_Return);
        }
        auto list = w.findChild<QListWidget *>("entities.list");
        QCOMPARE(list->count(), 5);
        auto map = cad::resources().value("cadapp://ui/map").toObject();
        for (auto id : map.keys())
            QVERIFY2(w.findChild<QObject *>(id), qPrintable(id));
        list->setCurrentRow(4);
        w.findChild<QAction *>("view.fit")->trigger();
        auto properties = w.findChild<QPlainTextEdit *>("properties");
        QTRY_VERIFY(properties->toPlainText().contains("radius"));
        w.findChild<QPushButton *>("guide.start")->click();
        auto annotate = [&](QString action, int source, QString position) {
            list->setCurrentRow(source);
            QTimer::singleShot(0, &w, [&] {
                auto dialog = w.findChild<QDialog *>("palette");
                if (!dialog)
                    return;
                if (auto edit = dialog->findChild<QLineEdit *>("palette.position"))
                    edit->setText(position);
                if (auto edit = dialog->findChild<QLineEdit *>("palette.holes"))
                    edit->setText(R"(["e2","e3","e4","e5"])");
                if (auto edit = dialog->findChild<QLineEdit *>("palette.height"))
                    edit->setText("4");
                dialog->findChild<QPushButton *>("palette.apply")->click();
                if (dialog->isVisible())
                    dialog->reject();
            });
            auto count = list->count();
            w.findChild<QAction *>(action)->trigger();
            QCOMPARE(list->count(), count + 1);
        };
        annotate("draw.hatch", 0, {});
        annotate("annotate.dimension.horizontal", 0, "[50,-10]");
        annotate("annotate.dimension.vertical", 0, "[-12,30]");
        annotate("annotate.dimension.diameter", 3, "[100,65]");
        annotate("draw.text", 0, "[20,68]");
        list->setCurrentRow(3);
        QTRY_VERIFY(properties->toPlainText().contains("radius"));
        w.findChild<QAction *>("view.fit")->trigger();
        if (qEnvironmentVariableIsSet("CAD_SCREENSHOT"))
            QVERIFY(w.grab().save(qEnvironmentVariable("CAD_SCREENSHOT")));
        bool opened = false;
        QTimer::singleShot(80, &w, [&] {
            if (auto dialog = w.findChild<QDialog *>("print.preview")) {
                opened = dialog->isVisible() && dialog->findChild<QPushButton *>("print.submit");
                dialog->reject();
            }
        });
        w.findChild<QAction *>("file.print")->trigger();
        QVERIFY(opened);
        auto lock = w.findChild<QCheckBox *>("layer.locked");
        QVERIFY(lock);
        lock->click();
        QCOMPARE(list->count(), 10);
        for (auto value : {"L", "0,0", "10,10"}) {
            input->setText(value);
            QTest::keyClick(input, Qt::Key_Return);
        }
        QCOMPARE(list->count(), 10);
        QVERIFY(w.findChild<QPlainTextEdit *>("automation.instructions")
                    ->toPlainText()
                    .contains("LOCKED_LAYER"));
    }
    void drawing() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto input = w.findChild<QLineEdit *>("command.input");
        auto list = w.findChild<QListWidget *>("entities.list");
        QVERIFY(input && list);
        auto enter = [&](QString text) {
            input->setText(text);
            QTest::keyClick(input, Qt::Key_Return);
        };
        enter("L");
        enter("0,0");
        QTest::keyClick(input, Qt::Key_Escape);
        QCOMPARE(list->count(), 0);
        enter("L");
        enter("0,0");
        enter("30,40");
        QCOMPARE(list->count(), 1);
        enter("C");
        enter("10,10");
        enter("0");
        QCOMPARE(list->count(), 1);
        enter("5");
        QCOMPARE(list->count(), 2);
        list->setCurrentRow(1);
        auto properties = w.findChild<QPlainTextEdit *>("properties");
        QVERIFY(properties);
        QTRY_VERIFY(properties->toPlainText().contains("radius"));
        auto data = QJsonDocument::fromJson(properties->toPlainText().toUtf8()).object();
        QCOMPARE(data["radius"].toDouble(), 5.);
        w.findChild<QAction *>("history.undo")->trigger();
        QCOMPARE(list->count(), 1);
        w.findChild<QAction *>("history.redo")->trigger();
        QCOMPARE(list->count(), 2);
        enter("REC");
        enter("0,0");
        enter("@10cm,50");
        QCOMPARE(list->count(), 3);
        enter("P");
        enter("1in,0");
        enter("A");
        enter("0,0");
        enter("3,-4");
        enter("3,4");
        QCOMPARE(list->count(), 5);
    }
    void symbolLibrary() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTimer::singleShot(0, &w, [&] {
            auto dialog = w.findChild<QDialog *>("palette");
            QTimer::singleShot(2000, dialog, &QDialog::reject);
            auto box = dialog->findChild<QComboBox *>("palette.symbol");
            QVERIFY(box);
            auto preview = dialog->findChild<QLabel *>("palette.preview");
            for (int i = 1; i < box->count(); i++) {
                box->setCurrentIndex(i);
                QVERIFY(!preview->isHidden());
                QVERIFY(!preview->pixmap().isNull());
            }
            QCOMPARE(box->count(), 9);
            QCOMPARE(dialog->findChild<QLineEdit *>("palette.name")->text(), "Drawing title");
            dialog->reject();
        });
        w.findChild<QAction *>("library.open")->trigger();
    }
    void interruptedCommit() {
        using namespace cad;
        DocumentService service;
        Bridge server(service, nullptr);
        server.status = [](QString) {};
        server.edited = [] { QFAIL("Disconnected transaction must not reach commit"); };
        server.listen();
        QLocalSocket client;
        client.connectToServer(localEndpoint(server.endpoint()));
        QTRY_VERIFY(server.pending());
        server.approve(true);
        QTRY_VERIFY(client.canReadLine());
        auto credential = QString::fromUtf8(client.readLine().trimmed());
        Obj input{{"api", 1},
                  {"doc", "d1"},
                  {"baseRev", 0},
                  {"mode", "commit"},
                  {"requestId", "stage"},
                  {"commands", Arr{schema("draw.line")["example"]}}};
        // A queued acknowledgement is not proof that the client is still present.
        client.write(
            compact({{"credential", credential}, {"tool", "cad_batch"}, {"input", input}}) + "\n" +
            compact({{"confirm", "old"}, {"commit", true}}) + "\n");
        client.flush();
        QTRY_VERIFY(server.connection().isEmpty());
        QVERIFY(service.model().entities().empty());
        QCOMPARE(service.model().revision(), 0);
    }
    void interruptedPublication() {
        using namespace cad;
        DocumentService service;
        Session human{true, true};
        auto result = service.call(human, "cad_batch",
                                   {{"api", 1},
                                    {"doc", "d1"},
                                    {"baseRev", 0},
                                    {"requestId", "seed"},
                                    {"mode", "commit"},
                                    {"commands", Arr{schema("draw.line")["example"]}}});
        QVERIFY(result["ok"].toBool());
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        for (auto extension : {"pdf", "dxf", "svg", "png"}) {
            Bridge server(service, nullptr);
            server.status = [](QString) {};
            server.edited = [] { QFAIL("Interrupted export changed the drawing"); };
            server.listen();
            // The server deliberately avoids a nested event loop while publishing.
            // Drop a real peer on a separate thread only after its final challenge.
            auto client = std::async(std::launch::async, [name = server.endpoint()] {
                QLocalSocket socket;
                socket.connectToServer(localEndpoint(name));
                if (!socket.waitForConnected(3000))
                    return false;
                auto line = [&]() -> QByteArray {
                    QDeadlineTimer limit(5000);
                    while (!socket.canReadLine())
                        if (limit.hasExpired() ||
                            !socket.waitForReadyRead(int(limit.remainingTime())))
                            return {};
                    return socket.readLine();
                };
                auto credential = QString::fromUtf8(line().trimmed());
                if (credential.size() != 72)
                    return false;
                Obj input{{"api", 1},           {"doc", "d1"},
                          {"baseRev", 1},       {"requestId", "publish"},
                          {"action", "export"}, {"mode", "commit"}};
                socket.write(
                    compact({{"tool", "cad_files"}, {"credential", credential}, {"input", input}}) +
                    "\n");
                socket.flush();
                auto challenge = QJsonDocument::fromJson(line()).object();
                socket.abort();
                return !challenge["confirm"].toString().isEmpty();
            });
            QTRY_VERIFY(server.pending());
            server.approve(false);
            auto path = dir.filePath(QString("drawing.") + extension);
            QVERIFY(server.allowExport(server.connection(), path));
            QTRY_VERIFY(server.connection().isEmpty());
            QVERIFY2(client.get(), extension);
            QVERIFY(!QFile::exists(path));
            QVERIFY(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).empty());
            QCOMPARE(service.model().revision(), 1);
        }
    }
    void exportPermission() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        cad::DocumentService service;
        cad::Session human{true, true};
        auto line = cad::schema("draw.line")["example"].toObject();
        auto result = service.call(human, "cad_batch",
                                   {{"api", 1},
                                    {"doc", "d1"},
                                    {"baseRev", 0},
                                    {"requestId", "seed"},
                                    {"mode", "commit"},
                                    {"commands", cad::Arr{line}}});
        QVERIFY(result["ok"].toBool());
        cad::Bridge server(service, nullptr);
        server.status = [](QString) {};
        server.edited = []() {};
        server.listen();
        QProcess client;
        client.start(QCoreApplication::applicationDirPath() + "/cadapp-mcp",
                     {"--stdio", "--attach", server.endpoint()});
        QVERIFY(client.waitForStarted());
        QTRY_VERIFY(server.pending());
        const auto output = dir.filePath("owner.pdf");
        QVERIFY(!server.allowExport({}, output));
        server.approve(false);
        client.write(
            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"test","version":"1"}}})"
            "\n");
        QTRY_VERIFY(client.canReadLine());
        QVERIFY(client.readLine().contains("serverInfo"));
        client.write(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"
                     "\n");
        auto request = [&](QString mode, QString id) {
            cad::Obj input{{"api", 1},     {"doc", "d1"},     {"baseRev", 1},
                           {"mode", mode}, {"requestId", id}, {"action", "export"}};
            client.write(
                cad::compact({{"jsonrpc", "2.0"},
                              {"id", id},
                              {"method", "tools/call"},
                              {"params", cad::Obj{{"name", "cad_files"}, {"arguments", input}}}}) +
                "\n");
        };
        server.prepare = [] { return true; };
        request("commit", "busy");
        QTRY_VERIFY(client.canReadLine());
        QVERIFY(client.readLine().contains("UI_BUSY"));
        server.prepare = [] { return false; };
        request("commit", "first");
        QTRY_VERIFY(client.canReadLine());
        QVERIFY(client.readLine().contains("PERMISSION_DENIED"));
        auto active = server.connection();
        QVERIFY(!server.allowExport("other", output));
        QVERIFY(server.allowExport(active, output));
        QVERIFY(!server.allowExport(active, dir.filePath("other.pdf")));
        request("preview", "preview");
        QTRY_VERIFY(client.canReadLine());
        QVERIFY(QJsonDocument::fromJson(client.readLine())
                    .object()["result"]
                    .toObject()["structuredContent"]
                    .toObject()["ok"]
                    .toBool());
        QVERIFY(!QFileInfo::exists(output));
        request("commit", "export");
        QTRY_VERIFY(client.canReadLine());
        QVERIFY(QJsonDocument::fromJson(client.readLine())
                    .object()["result"]
                    .toObject()["structuredContent"]
                    .toObject()["ok"]
                    .toBool());
        QVERIFY(QFileInfo::exists(output));
        request("commit", "again");
        QTRY_VERIFY(client.canReadLine());
        QVERIFY(client.readLine().contains("PERMISSION_DENIED"));
        server.stop();
        client.closeWriteChannel();
        QVERIFY(client.waitForFinished());
        QVERIFY(!server.allowExport(active, dir.filePath("other.pdf")));
    }
    void transportParity() {
        using namespace cad;
        Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto input = w.findChild<QLineEdit *>("command.input");
        for (auto t : {"L", "0,0", "30,40"}) {
            input->setText(t);
            QTest::keyClick(input, Qt::Key_Return);
        }
        auto line = schema("draw.line")["example"].toObject();
        auto dimension = schema("annotate.dimension.aligned")["example"].toObject();
        auto change = schema("modify.length")["example"].toObject();
        change["args"] = Obj{{"entity", "e1"}, {"length", 100}};
        auto invalid = change;
        invalid["args"] = Obj{{"entity", "e1"}, {"length", 0}};
        auto palette = [&](Obj step, bool valid) {
            w.findChild<QListWidget *>("entities.list")->setCurrentRow(0);
            bool applied = false;
            QString error;
            QTimer::singleShot(0, &w, [&] {
                auto dialog = w.findChild<QDialog *>("palette");
                if (!dialog)
                    return;
                QTimer::singleShot(3000, dialog, &QDialog::reject);
                auto args = step["args"].toObject();
                for (auto key : args.keys()) {
                    auto edit = dialog->findChild<QLineEdit *>("palette." + key);
                    QVERIFY(edit);
                    auto v = args[key];
                    edit->setText(
                        v.isArray() ? QString::fromUtf8(
                                          QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact))
                                    : v.toVariant().toString());
                }
                dialog->findChild<QPushButton *>("palette.apply")->click();
                applied = !dialog->isVisible();
                error = dialog->findChild<QLabel *>("palette.result")->text();
                if (!applied)
                    dialog->reject();
            });
            auto action = w.findChild<QAction *>(step["command"].toString());
            QVERIFY(action);
            action->trigger();
            QCOMPARE(applied, valid);
            if (!valid)
                QVERIFY(error.startsWith("DEGENERATE_GEOMETRY"));
        };
        auto snapshot = [&]() {
            auto path = dir.filePath(uuid() + ".cad2d");
            QFile file(path);
            if (!w.saveFile(path, true) || !file.open(QIODevice::ReadOnly))
                return Arr{};
            return QJsonDocument::fromJson(file.readAll()).object()["geometry"].toArray();
        };
        palette(dimension, true);
        auto initial = snapshot();
        QCOMPARE(initial.size(), 2);
        palette(invalid, false);
        QCOMPARE(snapshot(), initial);
        palette(change, true);
        auto edited = snapshot();
        QCOMPARE(edited.first().toObject()["end"].toArray(), (Arr{60, 80}));
        w.findChild<QAction *>("history.undo")->trigger();
        QCOMPARE(snapshot(), initial);

        for (bool bridge : {false, true}) {
            QProcess process;
            QStringList args =
                bridge ? QStringList{"--stdio", "--headless"} : QStringList{"serve", "--stdio"};
            args << "--workspace" << "memory" << "--allow" << "inspect,edit";
            process.start(QCoreApplication::applicationDirPath() +
                              (bridge ? "/cadapp-mcp" : "/cadapp-cli"),
                          args);
            QVERIFY(process.waitForStarted());
            int seq = 0;
            auto call = [&](QString method, Obj params) {
                bool tool = bridge && method.startsWith("cad_");
                if (tool) {
                    params = {{"name", method}, {"arguments", params}};
                    method = "tools/call";
                }
                process.write(compact({{"jsonrpc", "2.0"},
                                       {"method", method},
                                       {"params", params},
                                       {"id", ++seq}}) +
                              "\n");
                while (!process.canReadLine())
                    if (!process.waitForReadyRead(5000))
                        return Obj{};
                auto result =
                    QJsonDocument::fromJson(process.readLine()).object()["result"].toObject();
                return tool ? result["structuredContent"].toObject() : result;
            };
            if (bridge) {
                auto init =
                    call("initialize", {{"protocolVersion", "2025-06-18"},
                                        {"capabilities", Obj{}},
                                        {"clientInfo", Obj{{"name", "parity"}, {"version", "1"}}}});
                QVERIFY(init.contains("serverInfo"));
                process.write(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"
                              "\n");
            }
            auto run = [&](Obj step, int rev) {
                step["api"] = 1;
                step["doc"] = "d1";
                step["baseRev"] = rev;
                step["requestId"] = uuid();
                step["mode"] = "commit";
                return call(step.contains("action") ? "cad_history" : "cad_execute", step);
            };
            auto verify = [&](Arr expected, double length) {
                Obj query{{"api", 1}, {"doc", "d1"}, {"query", "entities"}};
                auto reply = call("cad_query", query);
                QCOMPARE(reply["data"].toObject()["items"].toArray(), expected);
                query["query"] = "measure";
                query["ids"] = Arr{"e2"};
                auto m = call("cad_query", query)["data"].toObject()["items"].toArray();
                QCOMPARE(m.size(), 1);
                QCOMPARE(m.first().toObject()["valueMm"].toDouble(), length);
            };
            QVERIFY(run(line, 0)["ok"].toBool());
            QVERIFY(run(dimension, 1)["ok"].toBool());
            QCOMPARE(run(invalid, 2)["error"].toObject()["code"].toString(),
                     QString("DEGENERATE_GEOMETRY"));
            verify(initial, 50);
            QVERIFY(run(change, 2)["ok"].toBool());
            verify(edited, 100);
            QVERIFY(run({{"action", "undo"}, {"undoId", "u3"}}, 3)["ok"].toBool());
            verify(initial, 50);
            process.closeWriteChannel();
            QVERIFY(process.waitForFinished());
            QCOMPARE(process.exitCode(), 0);
        }
    }
    void attachment() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto button = [&](QString id) { return w.findChild<QPushButton *>("connection." + id); };
        button("start")->click();
        QVERIFY2(button("copy")->isEnabled(),
                 qPrintable(w.findChild<QLabel *>("connection.status")->text()));
        button("copy")->click();
        auto config = QJsonDocument::fromJson(QApplication::clipboard()->text().toUtf8()).object();
        auto details = w.findChild<QLineEdit *>("connection.configuration");
        QVERIFY(details && details->isReadOnly() && details->isVisible());
        QCOMPARE(QJsonDocument::fromJson(details->text().toUtf8()).object(), config);
        QCOMPARE(QAccessible::queryAccessibleInterface(details)->text(QAccessible::Value),
                 details->text());
        auto client = config["mcpServers"].toObject()["commonscad"].toObject();
        QProcess mcp;
        QStringList arguments;
        for (auto arg : client["args"].toArray())
            arguments.append(arg.toString());
        mcp.start(client["command"].toString(), arguments);
        QVERIFY2(mcp.waitForStarted(), qPrintable(mcp.errorString()));
        QTRY_VERIFY(button("edit")->isEnabled());
        QVERIFY(!button("export")->isEnabled());
        button("edit")->click();
        QVERIFY(button("export")->isEnabled());
        mcp.write(
            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"test","version":"1"}}})"
            "\n");
        QTRY_VERIFY(mcp.canReadLine());
        QVERIFY(mcp.readLine().contains("serverInfo"));
        mcp.write(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"
                  "\n");
        mcp.write(R"({"jsonrpc":"2.0","id":4,"method":"tools/list"})"
                  "\n");
        QTRY_VERIFY(mcp.canReadLine());
        auto list = QJsonDocument::fromJson(mcp.readLine())
                        .object()["result"]
                        .toObject()["tools"]
                        .toArray();
        QSet<QString> names;
        for (auto v : list)
            names.insert(v.toObject()["name"].toString());
        QVERIFY(names.contains("cad_execute") && names.contains("cad_session") &&
                names.contains("cad_guide"));
        int seq = 5;
        for (QString name : {"cad_session", "cad_guide"}) {
            mcp.write(cad::compact({{"jsonrpc", "2.0"},
                                    {"id", seq},
                                    {"method", "tools/call"},
                                    {"params", cad::Obj{{"name", name}}}}) +
                      "\n");
            QTRY_VERIFY(mcp.canReadLine());
            auto envelope = QJsonDocument::fromJson(mcp.readLine()).object();
            QCOMPARE(envelope["id"].toInt(), seq++);
            auto reply = envelope["result"].toObject()["structuredContent"].toObject();
            QCOMPARE(reply["doc"].toString(), QString("d1"));
            QCOMPARE(reply["rev"].toInt(-1), 0);
            auto data = reply["data"].toObject();
            if (name == "cad_session") {
                QVERIFY(data["edit"].toBool() && data["inspect"].toBool());
                QVERIFY(!data["delete"].toBool(true) && !data["exportNew"].toBool(true));
            } else
                QCOMPARE(data["instructions"].toString(), cad::guide());
        }
        QByteArray request =
            R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"cad_execute","arguments":{"api":1,"doc":"d1","baseRev":0,"requestId":"r","mode":"commit","command":"draw.line","args":{"start":[0,0],"end":[30,40]}}}})"
            "\n";
        mcp.write(request);
        QTRY_VERIFY(mcp.canReadLine());
        QVERIFY(mcp.readLine().contains("entityId"));
        QCOMPARE(w.findChild<QListWidget *>("entities.list")->count(), 1);
        button("activity")->click();
        auto instructions = w.findChild<QPlainTextEdit *>("automation.instructions");
        auto log = instructions->toPlainText();
        QVERIFY(log.contains("cad_execute"));
        QVERIFY(!log.contains("30,40"));
        button("clear")->click();
        QVERIFY(!instructions->toPlainText().contains("cad_execute"));
        button("stop")->click();
        QVERIFY(!details->isVisible() && details->text().isEmpty());
        QVERIFY(!button("export")->isEnabled());
        mcp.write(
            R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"cad_query","arguments":{"api":1,"doc":"d1","query":"summary"}}})"
            "\n");
        QTRY_VERIFY(mcp.canReadLine());
        QVERIFY(mcp.readLine().contains("PERMISSION_DENIED"));
        mcp.closeWriteChannel();
        QVERIFY(mcp.waitForFinished());
    }
    void browseReference() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        bool inspected = false;
        QTimer::singleShot(0, &w, [&] {
            auto dialog = w.findChild<QDialog *>("reference");
            if (!dialog)
                return;
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            auto picker = dialog->findChild<QComboBox *>("reference.uri");
            auto text = dialog->findChild<QPlainTextEdit *>("reference.content");
            auto copy = dialog->findChild<QPushButton *>("reference.copy");
            QVERIFY(picker && text && copy);
            auto library = cad::resources();
            QCOMPARE(picker->count(), library.size());
            for (auto uri : {"cadapp://workflow/plate", "cadapp://command/modify.reassociate",
                             "cadapp://errors/LOCKED_LAYER"}) {
                picker->setCurrentText(uri);
                QVERIFY(copy->isEnabled());
                copy->click();
                QCOMPARE(
                    QJsonDocument::fromJson(QApplication::clipboard()->text().toUtf8()).object(),
                    library.value(uri).toObject());
            }
            picker->setCurrentText("missing");
            QVERIFY(!copy->isEnabled());
            inspected = true;
            dialog->reject();
        });
        w.findChild<QAction *>("guide.browse")->trigger();
        QVERIFY(inspected);
    }
    void discovery() {
        cad::Window w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto card = w.findChild<QPlainTextEdit *>("automation.instructions");
        QVERIFY(card);
        QCOMPARE(card->toPlainText(), cad::guide());
        QTest::keyClick(&w, Qt::Key_F1);
        QVERIFY(card->toPlainText().contains("mm"));
    }
};
QTEST_MAIN(Ui)
#include "ui.moc"
