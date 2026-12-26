#include "window.h"
#include "automation/bridge.h"
#include "commands/clipboard.h"
#include "io/export.h"
#include "io/native.h"
#include "palette.h"
#include "render/canvas.h"
#include "shortcuts.h"
#include <QPrintDialog>
#include <QPrintPreviewWidget>
#include <QPrinter>
#include <QtWidgets>
namespace cad {
bool Window::discard() {
    if (!service.model().dirty())
        return true;
    auto answer = QMessageBox::question(
        this, tr("Unsaved drawing"), tr("Save changes before closing this drawing?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && save());
}
void Window::closeEvent(QCloseEvent *e) {
    if (!discard())
        e->ignore();
    else
        recovery.clear();
}
Window::Window(bool enableRecovery, bool checkSnapshots)
    : recovery(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
               "/recovery") {
    setWindowTitle(tr("CommonsCAD — Model [*]"));
    resize(1320, 820);
    setStyleSheet(R"(
        QToolBar#draft { padding: 4px; spacing: 2px; border-bottom: 1px solid palette(mid); }
        QToolBar#draft QToolButton { padding: 5px 7px; }
        QDockWidget::title { padding: 6px; background: palette(alternate-base); }
        QDockWidget QPushButton { padding: 4px 6px; }
        QDockWidget QLineEdit, QDockWidget QComboBox { padding: 4px; }
        QListWidget::item { padding: 4px; }
        QLineEdit#command\.input { padding: 7px; }
        QLabel[heading="true"] { font-weight: bold; padding: 5px 0px 2px; }
        QStatusBar { padding: 2px; }
        )");
    auto canvas = new Canvas(service);
    auto area = new QWidget;
    auto column = new QVBoxLayout(area);
    column->setContentsMargins(0, 0, 0, 0);
    column->addWidget(canvas, 1);
    auto line = new QLineEdit;
    line->setObjectName("command.input");
    line->setAccessibleName(tr("Command or numeric input"));
    line->setPlaceholderText(
        tr("P Point   L Line   A Arc   C Circle   REC Rectangle   Esc Cancel"));
    auto inputRow = new QHBoxLayout;
    inputRow->setSpacing(4);
    inputRow->addWidget(line, 1);
    auto confirmInput = new QPushButton(tr("Enter"));
    confirmInput->setObjectName("command.enter");
    confirmInput->setAccessibleName(tr("Submit command input"));
    confirmInput->setToolTip(tr("Apply command or numeric input (Enter)"));
    inputRow->addWidget(confirmInput);
    auto cancelInput = new QPushButton(tr("Cancel"));
    cancelInput->setObjectName("command.cancel");
    cancelInput->setAccessibleName(tr("Cancel active tool"));
    cancelInput->setToolTip(tr("Discard the in-progress input and return to selection (Esc)"));
    inputRow->addWidget(cancelInput);
    column->addLayout(inputRow);
    setCentralWidget(area);
    auto bar = addToolBar(tr("Drafting"));
    bar->setObjectName("draft");
    auto file = menuBar()->addMenu(tr("&File"));
    auto edit = menuBar()->addMenu(tr("&Edit"));
    auto draw = menuBar()->addMenu(tr("&Draw"));
    auto help = menuBar()->addMenu(tr("&Help"));
    auto dock = new QDockWidget(tr("Automation && integration"), this);
    dock->setObjectName("automation");
    addDockWidget(Qt::RightDockWidgetArea, dock);
    // Keep the current instructions directly in the dock and always visible.
    // Only the action list scrolls on short displays.
    auto panel = new QWidget;
    dock->setWidget(panel);
    auto overview = new QVBoxLayout(panel);
    auto heading = [](QBoxLayout *where, QString title) {
        auto label = new QLabel(title);
        label->setProperty("heading", true);
        where->addWidget(label);
    };
    heading(overview, tr("Current tool"));
    auto state = new QLabel;
    state->setWordWrap(true);
    state->setObjectName("tool.state");
    state->setTextFormat(Qt::PlainText);
    overview->addWidget(state);
    auto card = new QPlainTextEdit;
    card->setReadOnly(true);
    card->setTabChangesFocus(true);
    card->setMinimumSize(300, 140);
    card->setObjectName("automation.instructions");
    card->setAccessibleName(tr("Operating instructions"));
    card->document()->setDocumentMargin(10);
    overview->addWidget(card, 2);
    auto scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setMinimumHeight(120);
    scroll->setAccessibleName(tr("Automation actions and local connections"));
    auto actions = new QWidget;
    auto layout = new QVBoxLayout(actions);
    layout->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(actions);
    overview->addWidget(scroll, 3);
    auto controls = new QGridLayout;
    controls->setSpacing(5);
    layout->addLayout(controls);
    auto action = [&](QMenu *menu, QString id, QString title, QKeySequence key, auto callback) {
        auto a = menu->addAction(title);
        a->setObjectName(id);
        a->setShortcut(key);
        bar->addAction(a);
        auto w = bar->widgetForAction(a);
        w->setObjectName(id);
        w->setAccessibleName(title);
        connect(a, &QAction::triggered, this, callback);
        return a;
    };
    auto button = [&](QString id, QString title, auto callback) {
        auto b = new QPushButton(title);
        b->setObjectName(id);
        b->setAccessibleName(title);
        if (id.startsWith("connection."))
            layout->addWidget(b);
        else {
            int i = controls->count();
            controls->addWidget(b, i / 2, i % 2);
        }
        connect(b, &QPushButton::clicked, this, callback);
        return b;
    };
    auto listDock = new QDockWidget(tr("Entities"), this);
    listDock->setObjectName("entities");
    addDockWidget(Qt::LeftDockWidgetArea, listDock);
    auto inspector = new QWidget;
    listDock->setWidget(inspector);
    auto rows = new QVBoxLayout(inspector);
    heading(rows, tr("Active layer"));
    auto layers = new QComboBox;
    layers->setObjectName("layer.active");
    layers->setAccessibleName(tr("Current drawing layer"));
    rows->addWidget(layers);
    auto visible = new QCheckBox(tr("Visible"));
    visible->setObjectName("layer.visible");
    auto options = new QHBoxLayout;
    rows->addLayout(options);
    options->addWidget(visible);
    auto locked = new QCheckBox(tr("Locked"));
    locked->setObjectName("layer.locked");
    options->addWidget(locked);
    auto flags = [=, this] {
        auto found = service.model().layers().find(layers->currentText().toStdString());
        if (found == service.model().layers().end())
            return;
        visible->setChecked(found->second.visible);
        locked->setChecked(found->second.locked);
    };
    connect(layers, &QComboBox::currentTextChanged, this, flags);
    auto addLayer = new QPushButton(tr("New layer"));
    addLayer->setObjectName("layer.set");
    rows->addWidget(addLayer);
    auto move = new QPushButton(tr("Move selected"));
    move->setObjectName("modify.move");
    rows->addWidget(move);
    heading(rows, tr("Selection"));
    auto search = new QLineEdit;
    search->setObjectName("entities.filter");
    search->setPlaceholderText(tr("ID, type or layer"));
    search->setAccessibleDescription(tr("Enter an ID, search for text or use layer=, type=, color= "
                                        "or linetype= for an exact match."));
    search->setToolTip(search->accessibleDescription());
    search->setAccessibleName(tr("Filter entities"));
    auto findRow = new QHBoxLayout;
    rows->addLayout(findRow);
    findRow->addWidget(search, 1);
    auto selectFirst = new QPushButton(tr("Select first"));
    selectFirst->setObjectName("entities.first");
    selectFirst->setAccessibleName(tr("Select first result"));
    selectFirst->setToolTip(tr("Select the first matching entity (Enter in the filter)"));
    findRow->addWidget(selectFirst);
    auto counter = new QLabel;
    counter->setObjectName("entities.count");
    counter->setWordWrap(true);
    rows->addWidget(counter);
    auto list = new QListWidget;
    list->setObjectName("entities.list");
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setAccessibleName(tr("Drawing entities"));
    list->setAlternatingRowColors(true);
    rows->addWidget(list);
    heading(rows, tr("Properties · mm"));
    auto props = new QPlainTextEdit;
    props->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    props->setReadOnly(true);
    props->setObjectName("properties");
    props->setAccessibleName(tr("Exact geometry in millimetres"));
    props->setMaximumHeight(180);
    props->setTabChangesFocus(true);
    rows->addWidget(props);
    auto copyProps = new QPushButton(tr("Copy properties"));
    copyProps->setObjectName("properties.copy");
    copyProps->setAccessibleName(copyProps->text());
    rows->addWidget(copyProps);
    connect(copyProps, &QPushButton::clicked, this, [props] {
        if (!props->toPlainText().isEmpty())
            QApplication::clipboard()->setText(props->toPlainText());
    });
    auto bridge = new Bridge(service, this);
    auto refresh = [=, this] {
        auto active = layers->currentText();
        QSignalBlocker block(layers);
        layers->clear();
        for (const auto &name : service.model().drafting().order)
            layers->addItem(QString::fromStdString(name));
        layers->setCurrentText(active);
        flags();
        auto current = canvas->state();
        auto text = tr("%1 | Step %2 | mm | %3 | Esc cancels")
                        .arg(current["tool"].toString())
                        .arg(current["step"].toInt())
                        .arg(current["next"].toString());
        text += tr(" | UCS %1").arg(current["ucs"].toString());
        if (!service.model().drafting().isolate.empty())
            text += tr(" | Isolated %1")
                        .arg(QString::fromStdString(service.model().drafting().isolate));
        if (!lastError.empty())
            text += "\n" + lastError["code"].toString() + " — " + lastError["remedy"].toString();
        if (!canvas->overrideMode.isEmpty())
            text += tr(" | Next snap %1").arg(canvas->overrideMode);
        state->setText(text);
        line->setAccessibleDescription(text);
        canvas->setToolTip(text);
        statusBar()->showMessage(text.section('\n', 0, 0));
        setWindowModified(service.model().dirty());
        canvas->setAccessibleDescription(tr("%1 entities. %2. Selected %3")
                                             .arg(service.model().entities().size())
                                             .arg(text, QString::number(canvas->selection.size())));
        QSignalBlocker blocker(list);
        list->clear();
        props->clear();
        QSet<QString> valid;
        QString layerSummary, typeSummary;
        auto filter = search->text().trimmed();
        auto field = filter.section('=', 0, 0).toLower();
        auto value = filter.section('=', 1).trimmed();
        if (!filter.contains('='))
            field.clear();
        bool exact = false;
        int number = filter.mid(1).toInt(&exact);
        exact = exact && filter.toLower() == identifier(number);
        int matches = 0;
        constexpr int maxRows = 200;
        for (auto &e : service.model().entities()) {
            if (!service.model().visible(e))
                continue;
            auto id = identifier(e.id);
            auto label = id + "  " + kind(e.shape) + "  " + QString::fromStdString(e.layer);
            if (canvas->selection.contains(id)) {
                auto group = QString::fromStdString(e.layer);
                if (valid.isEmpty()) {
                    layerSummary = group;
                    typeSummary = kind(e.shape);
                    props->setPlainText(QJsonDocument(describe(e)).toJson());
                } else {
                    if (layerSummary != group)
                        layerSummary = tr("Mixed");
                    if (typeSummary != kind(e.shape))
                        typeSummary = tr("Mixed");
                }
                valid.insert(id);
            }
            auto &appearance = service.model().layers().at(e.layer);
            if (!filter.isEmpty()) {
                auto matchesField = [&](const QString &actual) {
                    return actual.compare(value, Qt::CaseInsensitive) == 0;
                };
                bool include =
                    exact              ? number == e.id
                    : field == "type"  ? matchesField(kind(e.shape))
                    : field == "layer" ? matchesField(QString::fromStdString(e.layer))
                    : field == "color" ? matchesField(QString::fromStdString(appearance.color))
                    : field == "linetype"
                        ? matchesField(QString::fromStdString(appearance.pattern))
                        : (label + " " +
                           QString::fromStdString(appearance.color + " " + appearance.pattern))
                              .contains(filter, Qt::CaseInsensitive);
                if (!include)
                    continue;
            }
            if (++matches > maxRows)
                continue;
            auto item = new QListWidgetItem(label, list);
            item->setData(Qt::UserRole, id);
            if (valid.contains(id)) {
                if (!list->currentItem())
                    list->setCurrentItem(item, QItemSelectionModel::NoUpdate);
                item->setSelected(true);
            }
        }
        counter->setText(
            matches > maxRows
                ? tr("First %1 of %2. Filter by ID, layer or type.").arg(maxRows).arg(matches)
                : tr("%1 matching · %2 selected").arg(matches).arg(valid.size()));
        list->setAccessibleDescription(counter->text());
        canvas->selection = valid;
        if (valid.size() > 1)
            props->setPlainText(tr("%1 selected\nLayer %2\nType %3")
                                    .arg(valid.size())
                                    .arg(layerSummary, typeSummary));
        copyProps->setEnabled(!valid.isEmpty());
        selectFirst->setEnabled(list->count() > 0);
        auto snapshot = canvas->state();
        snapshot["layer"] = layers->currentText();
        if (!lastError.empty())
            snapshot["error"] = lastError;
        if (canvas->pointer)
            canvas->pointer(snapshot);
        else
            service.setUiState(snapshot);
        move->setEnabled(!valid.isEmpty() && valid.size() <= 256);
        canvas->update();
    };
    auto position = new QLabel;
    position->setObjectName("view.coordinates");
    position->setAccessibleName(tr("Local coordinates and zoom"));
    statusBar()->addPermanentWidget(position);
    canvas->pointer = [=, this](Obj current) {
        auto local = service.model().drafting().frame().local(point(current.value("cursor")));
        auto candidate = current.value("candidate").toObject().value("kind").toString();
        position->setText(tr("%1  X %2  Y %3 mm  ·  %4 px/mm")
                              .arg(candidate)
                              .arg(local.x, 0, 'f', 3)
                              .arg(local.y, 0, 'f', 3)
                              .arg(current.value("pixelsPerMm").toDouble(), 0, 'g', 4));
        current["layer"] = layers->currentText();
        if (!lastError.empty())
            current["error"] = lastError;
        service.setUiState(current);
    };
    bridge->prepare = [=, this] {
        auto snapshot = canvas->state();
        auto focus = QApplication::focusWidget();
        auto modal = QApplication::activeModalWidget();
        if (focus && isAncestorOf(focus))
            snapshot["focus"] = focus->objectName();
        if (modal)
            snapshot["modal"] =
                modal->objectName().isEmpty() ? QStringLiteral("dialog") : modal->objectName();
        snapshot["layer"] = layers->currentText();
        if (!lastError.empty())
            snapshot["error"] = lastError;
        service.setUiState(snapshot);
        return modal != nullptr;
    };
    auto view = menuBar()->addMenu(tr("&View"));
    auto zoom = view->addAction(tr("Zoom window"));
    zoom->setObjectName("view.zoomWindow");
    zoom->setShortcut(QKeySequence("Ctrl+2"));
    connect(zoom, &QAction::triggered, canvas, &Canvas::zoomWindow);
    auto previous = view->addAction(tr("Previous view"));
    previous->setObjectName("view.previous");
    previous->setShortcut(QKeySequence("Ctrl+3"));
    connect(previous, &QAction::triggered, canvas, &Canvas::previousView);
    auto appearance = view->addMenu(tr("Appearance"));
    auto theme = appearance->addMenu(tr("Application theme"));
    auto schemes = new QActionGroup(theme);
    for (auto [label, mode] : {std::pair{tr("Follow system"), Qt::ColorScheme::Unknown},
                               {tr("Light"), Qt::ColorScheme::Light},
                               {tr("Dark"), Qt::ColorScheme::Dark}}) {
        auto item = theme->addAction(label);
        item->setCheckable(true);
        item->setObjectName("theme." + QString::number(int(mode)));
        schemes->addAction(item);
        connect(theme, &QMenu::aboutToShow, this,
                [=] { item->setChecked(qApp->property("scheme").toInt() == int(mode)); });
        connect(item, &QAction::triggered, this, [=] {
            qApp->setProperty("scheme", int(mode));
            qApp->styleHints()->setColorScheme(mode);
            if (enableRecovery)
                QSettings().setValue("scheme", int(mode));
        });
    }
    if (enableRecovery) {
        QSettings preferences;
        if (!qApp->property("scheme").isValid()) {
            int mode = std::clamp(preferences.value("scheme").toInt(), 0, 2);
            qApp->setProperty("scheme", mode);
            qApp->styleHints()->setColorScheme(Qt::ColorScheme(mode));
        }
        auto background = preferences.value("canvasColor").value<QColor>();
        if (background.isValid())
            canvas->background = background;
        canvas->trueWeights = preferences.value("trueLineweights", false).toBool();
    }
    auto recolor = [=](QColor color) {
        if (!color.isValid())
            return;
        canvas->background = color;
        if (enableRecovery)
            QSettings().setValue("canvasColor", color);
        canvas->update();
        canvas->changed();
    };
    auto background = appearance->addAction(tr("Canvas color…"));
    background->setObjectName("view.background");
    connect(background, &QAction::triggered, this, [=, this] {
        recolor(QColorDialog::getColor(canvas->background, this, tr("Canvas color")));
    });
    auto paper = appearance->addAction(tr("Light canvas"));
    paper->setObjectName("view.light");
    connect(paper, &QAction::triggered, this, [=] { recolor(QColor("#f7f8fa")); });
    auto slate = appearance->addAction(tr("Dark canvas"));
    slate->setObjectName("view.dark");
    connect(slate, &QAction::triggered, this, [=] { recolor(QColor("#14202c")); });
    auto weights = appearance->addAction(tr("True lineweights"));
    weights->setObjectName("view.weights");
    weights->setCheckable(true);
    weights->setChecked(canvas->trueWeights);
    weights->setToolTip(
        tr("Scale layer widths with zoom in model space. Plots retain their specified widths."));
    connect(weights, &QAction::toggled, this, [=](bool on) {
        canvas->trueWeights = on;
        if (enableRecovery)
            QSettings().setValue("trueLineweights", on);
        canvas->update();
        canvas->changed();
    });
    auto construction = view->addAction(tr("Show construction geometry"));
    construction->setObjectName("view.construction");
    construction->setCheckable(true);
    construction->setChecked(true);
    connect(construction, &QAction::toggled, this, [=](bool on) {
        canvas->construction = on;
        canvas->begin();
    });
    auto constraints = view->addAction(tr("Show sketch constraints"));
    constraints->setObjectName("view.constraints");
    constraints->setCheckable(true);
    constraints->setShortcut(QKeySequence("Ctrl+Shift+K"));
    connect(constraints, &QAction::toggled, this, [=](bool on) {
        canvas->showConstraints = on;
        canvas->update();
        canvas->changed();
    });
    auto component = view->addAction(tr("Inspect linked sketch"));
    component->setObjectName("inspect.component");
    component->setToolTip(tr("Select one sketch primitive to report its connected entities and "
                             "remaining degrees of freedom."));
    connect(component, &QAction::triggered, this, [=, this] {
        dock->show();
        dock->raise();
        card->setFocus();
        auto id = canvas->selected();
        if (id.isEmpty()) {
            card->setPlainText(tr("Select one sketch point, line, circle or arc, then choose "
                                  "Inspect linked sketch."));
            return;
        }
        auto reply = service.call(
            owner, "cad_query",
            {{"api", 1}, {"doc", service.doc()}, {"query", "component"}, {"ids", Arr{id}}});
        if (!reply["ok"].toBool()) {
            auto issue = reply.value("error").toObject();
            card->setPlainText(
                tr("Cannot inspect %1. Select a supported sketch primitive.\n%2\n%3")
                    .arg(id, issue.value("code").toString(), issue.value("remedy").toString()));
            return;
        }
        auto data = reply.value("data").toObject();
        auto summary =
            data.value("status") == "fully" ? tr("Fully constrained") : tr("Under-constrained");
        card->setPlainText(tr("%1 · %2 degrees of freedom\nRoot %3 · %4 variables · driver rank %5 "
                              "· relation rank %6\nMembers %7")
                               .arg(summary)
                               .arg(data["degreesOfFreedom"].toInt())
                               .arg(data["root"].toString())
                               .arg(data["variables"].toInt())
                               .arg(data["driverRank"].toInt())
                               .arg(data["relationRank"].toInt())
                               .arg(data["ids"].toVariant().toStringList().join(", ")));
    });
    auto inspectPaths = view->addAction(tr("Check selected contours"));
    inspectPaths->setObjectName("inspect.topology");
    inspectPaths->setShortcut(QKeySequence("Ctrl+Shift+J"));
    connect(inspectPaths, &QAction::triggered, this, [=, this] {
        dock->show();
        dock->raise();
        const auto ids = canvas->selection.values();
        if (ids.empty() || ids.size() > 100) {
            card->setPlainText(tr("Select 1–100 lines, arcs, polylines, rectangles or circles."));
            return;
        }
        auto reply = service.call(owner, "cad_query",
                                  {{"api", 1},
                                   {"doc", service.doc()},
                                   {"query", "topology"},
                                   {"ids", Arr::fromStringList(ids)}});
        const auto data = reply.value("data").toObject();
        QStringList lines;
        if (reply["ok"].toBool()) {
            for (auto item : data["components"].toArray()) {
                auto row = item.toObject();
                lines << row["status"].toString() + "  " +
                             row["ids"].toVariant().toStringList().join(", ");
            }
            lines << tr("%1 free ends, %2 gaps within %3 mm")
                         .arg(data["endpoints"].toArray().size())
                         .arg(data["gaps"].toArray().size())
                         .arg(data["gapMm"].toDouble());
        }
        card->setPlainText(lines.join("\n") + "\n" +
                           QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Indented)));
        card->setFocus();
    });
    auto measureAction = view->addAction(tr("Measure selected"));
    measureAction->setObjectName("inspect.measure");
    connect(measureAction, &QAction::triggered, this, [=, this] {
        auto ids = canvas->selection.values();
        ids.sort();
        if (ids.empty() || ids.size() > 100) {
            card->setPlainText(tr("Select 1–100 entities to measure."));
            dock->show();
            return;
        }
        auto reply = service.call(owner, "cad_query",
                                  {{"api", 1},
                                   {"doc", service.doc()},
                                   {"query", "measure"},
                                   {"ids", Arr::fromStringList(ids)}});
        card->setPlainText(QJsonDocument(reply).toJson(QJsonDocument::Indented));
        dock->show();
    });
    view->addAction(listDock->toggleViewAction());
    auto fitSelection = view->addAction(tr("Fit selection"));
    fitSelection->setObjectName("view.fitSelection");
    fitSelection->setShortcut(QKeySequence("Ctrl+1"));
    connect(fitSelection, &QAction::triggered, this, [=] {
        if (!canvas->selection.empty())
            canvas->fit(true);
    });
    for (bool group : {true, false}) {
        auto choose = (group ? edit : view)
                          ->addAction(group ? tr("Select group…") : tr("Recall named view…"));
        choose->setObjectName(group ? "selection.group" : "view.recall");
        connect(choose, &QAction::triggered, this, [=, this] {
            auto &d = service.model().drafting();
            QStringList keys;
            if (group) {
                for (auto &[n, _] : d.groups)
                    keys.append(QString::fromStdString(n));
            } else {
                for (auto &[n, _] : d.cameras)
                    keys.append(QString::fromStdString(n));
            }
            if (keys.empty()) {
                statusBar()->showMessage(group ? tr("Create a group using Ctrl+K, group.set")
                                               : tr("Save a view using Ctrl+K, view.define"),
                                         5000);
                return;
            }
            auto rev = service.model().revision();
            auto key = QInputDialog::getItem(this, choose->text(), tr("Name"), keys, 0, false);
            if (key.isEmpty() || rev != service.model().revision())
                return;
            if (!group) {
                canvas->recall(d.cameras.at(key.toStdString()));
                return;
            }
            canvas->begin();
            for (auto id : d.groups.at(key.toStdString()))
                canvas->selection.insert(identifier(id));
            refresh();
        });
    }
    auto byLayer = edit->addAction(tr("Select active layer"));
    byLayer->setObjectName("selection.layer");
    connect(byLayer, &QAction::triggered, this, [=, this] {
        canvas->begin();
        for (auto &item : service.model().entities())
            if (service.model().visible(item) && item.layer == layers->currentText().toStdString())
                canvas->selection.insert(identifier(item.id));
        refresh();
    });
    view->addAction(dock->toggleViewAction());
    auto inspectShortcut = new QShortcut(QKeySequence("Ctrl+Shift+E"), this);
    connect(inspectShortcut, &QShortcut::activated, this, [=] {
        listDock->show();
        listDock->raise();
        search->setFocus();
        search->selectAll();
    });
    connect(search, &QLineEdit::returnPressed, selectFirst, &QPushButton::click);
    connect(selectFirst, &QPushButton::clicked, this, [list] {
        list->setCurrentRow(0, QItemSelectionModel::ClearAndSelect);
        list->setFocus();
    });
    canvas->changed = refresh;
    connect(layers, &QComboBox::activated, this, refresh);
    connect(search, &QLineEdit::textChanged, this, [=] {
        canvas->selection.clear();
        refresh();
    });
    connect(list, &QListWidget::itemSelectionChanged, this, [=] {
        canvas->selection.clear();
        for (auto item : list->selectedItems())
            canvas->selection.insert(item->data(Qt::UserRole).toString());
        QTimer::singleShot(0, canvas, refresh);
    });
    auto report = [=, this](Obj reply) {
        lastError = reply["error"].toObject();
        if (!lastError.empty()) {
            dock->show();
            card->setPlainText(compact(lastError));
        }
        refresh();
        return reply["ok"].toBool();
    };
    auto send = [=, this](QString name, Obj input) {
        input["doc"] = service.doc();
        input["api"] = 1;
        input["requestId"] = uuid();
        input["mode"] = "commit";
        return report(service.call(owner, name, input));
    };
    canvas->submit = [=, this](Obj request) {
        if (request.empty())
            return report(error({"INVALID_ARGUMENT", "numeric input"}));
        if (request["command"].toString().startsWith("draw.")) {
            auto args = request["args"].toObject();
            args["layer"] = layers->currentText();
            request["args"] = args;
        }
        if (!send("cad_execute", request))
            return false;
        request.remove("baseRev");
        lastCommand = request;
        return true;
    };
    auto clipAction = [&](QString id, QString label, QKeySequence key, auto callback) {
        auto act = edit->addAction(label);
        act->setObjectName(id);
        act->setShortcut(key);
        act->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        canvas->addAction(act);
        list->addAction(act);
        connect(act, &QAction::triggered, this, callback);
    };
    constexpr auto mime = "application/x-commonscad-fragment+json";
    auto capture = [=, this](bool cut) {
        auto ids = canvas->selection.values();
        ids.sort();
        try {
            auto chunk = compact(copyFragment(service.model(), Arr::fromStringList(ids)));
            require(chunk.size() <= 1024 * 1024, "selection", "RESOURCE_LIMIT");
            if (cut) {
                Arr steps;
                for (auto &id : ids)
                    steps.append(Obj{{"command", "modify.delete"}, {"args", Obj{{"entity", id}}}});
                if (!send("cad_batch",
                          {{"commands", steps}, {"baseRev", service.model().revision()}}))
                    return;
            }
            auto data = new QMimeData;
            data->setData(mime, chunk);
            QApplication::clipboard()->setMimeData(data);
            statusBar()->showMessage(tr("Copied %1 entities").arg(ids.size()), 3000);
        } catch (Failure f) {
            report(error(f));
        }
    };
    auto paste = [=, this](bool original) {
        auto data = QApplication::clipboard()->mimeData();
        auto bytes = data ? data->data(mime) : QByteArray{};
        if (bytes.isEmpty() || bytes.size() > 1024 * 1024) {
            report(error({"INVALID_ARGUMENT", "clipboard"}));
            return;
        }
        auto fragment = QJsonDocument::fromJson(bytes).object();
        auto revision = service.model().revision();
        Point offset;
        if (!original) {
            bool ok = false;
            auto answer = QInputDialog::getText(this, tr("Paste"), tr("Displacement dx,dy in mm"),
                                                QLineEdit::Normal, "10,0", &ok);
            if (!ok)
                return;
            auto values = QJsonDocument::fromJson(("[" + answer + "]").toUtf8()).array();
            if (values.size() != 2 || !values.at(0).isDouble() || !values.at(1).isDouble()) {
                report(error({"INVALID_ARGUMENT", "delta"}));
                return;
            }
            offset = point(values);
        }
        send("cad_execute", {{"command", "edit.paste"},
                             {"args", Obj{{"fragment", fragment}, {"delta", xy(offset)}}},
                             {"baseRev", revision}});
    };
    clipAction("edit.copy", tr("Copy selection"), QKeySequence::Copy, [=] { capture(false); });
    clipAction("edit.cut", tr("Cut selection"), QKeySequence::Cut, [=] { capture(true); });
    clipAction("edit.pasteAt", tr("Paste with displacement…"), QKeySequence::Paste,
               [=] { paste(false); });
    clipAction("edit.pasteOriginal", tr("Paste at original coordinates"),
               QKeySequence("Ctrl+Shift+V"), [=] { paste(true); });
    auto setLayer = [=](QString name, bool show, bool lock, int revision) {
        return canvas->submit({{"baseRev", revision},
                               {"command", "layer.set"},
                               {"args", Obj{{"name", name}, {"visible", show}, {"locked", lock}}}});
    };
    auto changeFlags = [=, this] {
        setLayer(layers->currentText(), visible->isChecked(), locked->isChecked(),
                 service.model().revision());
    };
    connect(visible, &QCheckBox::clicked, this, changeFlags);
    connect(locked, &QCheckBox::clicked, this, changeFlags);
    addLayer->setToolTip(schema("layer.set")["instructions"].toString());
    connect(addLayer, &QPushButton::clicked, this, [=, this] {
        int rev = service.model().revision();
        bool ok = false;
        auto name = QInputDialog::getText(this, tr("New layer"), tr("Unique name"),
                                          QLineEdit::Normal, {}, &ok);
        if (!ok)
            return;
        if (service.model().layers().contains(name.toStdString())) {
            report(error({"INVALID_ARGUMENT", "duplicate layer"}));
            return;
        }
        if (setLayer(name, true, false, rev))
            layers->setCurrentText(name);
    });
    move->setToolTip(schema("modify.move")["instructions"].toString());
    connect(move, &QPushButton::clicked, this, [=, this] {
        int rev = service.model().revision();
        auto targets = canvas->selection.values();
        targets.sort();
        bool ok = false;
        auto text = QInputDialog::getText(this, tr("Move selected"), tr("Enter dx,dy in mm"),
                                          QLineEdit::Normal, {}, &ok);
        if (!ok)
            return;
        auto parts = text.split(',');
        bool a = false, b = false;
        auto x = parts.first().toDouble(&a), y = parts.last().toDouble(&b);
        if (parts.size() != 2 || !a || !b) {
            report(error({"INVALID_ARGUMENT", "delta"}));
            return;
        }
        Arr steps;
        for (auto target : targets)
            steps.append(Obj{{"command", "modify.move"},
                             {"args", Obj{{"entity", target}, {"delta", Arr{x, y}}}}});
        if (send("cad_batch", {{"baseRev", rev}, {"commands", steps}}))
            lastCommand = {{"commands", steps}};
    });
    auto completion = new QCompleter(QStringList{"L", "PL", "C", "A", "P", "REC", "O", "TR", "EX",
                                                 "M", "CO", "RO", "MI", "DI", "UNDO"},
                                     line);
    completion->setCaseSensitivity(Qt::CaseInsensitive);
    line->setCompleter(completion);
    struct Entries {
        QStringList lines;
        qsizetype at = 0;
        QString draft, last;
    };
    auto entries = std::make_shared<Entries>();
    for (auto key : {Qt::Key_Up, Qt::Key_Down}) {
        auto recall = new QShortcut(QKeySequence(key), line);
        recall->setContext(Qt::WidgetShortcut);
        connect(recall, &QShortcut::activated, line, [=] {
            if (entries->at == entries->lines.size())
                entries->draft = line->text();
            entries->at = std::clamp<qsizetype>(entries->at + (key == Qt::Key_Up ? -1 : 1), 0,
                                                entries->lines.size());
            line->setText(entries->at == entries->lines.size() ? entries->draft
                                                               : entries->lines.at(entries->at));
            line->selectAll();
        });
    }
    auto enterInput = [=, this] {
        auto str = line->text().trimmed();
        if (str.isEmpty() && canvas->state().value("tool") == "select" && !entries->last.isEmpty())
            str = entries->last;
        if (!str.isEmpty()) {
            if (entries->lines.size() == 100)
                entries->lines.removeFirst();
            entries->lines.append(str);
            entries->at = entries->lines.size();
        }
        if (QStringList{"P", "L", "C", "REC", "PL", "A"}.contains(str.toUpper()))
            entries->last = str;
        line->clear();
        static const QMap<QString, QString> aliases = {
            {"O", "modify.offset"},    {"TR", "modify.trim"},   {"EX", "modify.extend"},
            {"CO", "modify.copy"},     {"RO", "modify.rotate"}, {"MI", "modify.mirror"},
            {"DI", "inspect.measure"}, {"UNDO", "history.undo"}};
        auto alias = str.trimmed().toUpper();
        if (alias == "M") {
            move->click();
            return;
        }
        if (aliases.contains(alias)) {
            findChild<QAction *>(aliases[alias])->trigger();
            return;
        }
        canvas->enter(str);
    };
    connect(line, &QLineEdit::returnPressed, this, enterInput);
    connect(confirmInput, &QPushButton::clicked, this, [=] {
        line->setFocus();
        enterInput();
    });
    auto cancel = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    auto resetInput = [=, this] {
        lastError = {};
        line->clear();
        canvas->begin();
    };
    connect(cancel, &QShortcut::activated, this, resetInput);
    connect(cancelInput, &QPushButton::clicked, this, resetInput);
    auto focus = new QShortcut(QKeySequence("Ctrl+L"), this);
    connect(focus, &QShortcut::activated, line, [=] { line->setFocus(); });
    action(file, "file.new", tr("New"), QKeySequence::New, [=, this] {
        if (newTab) {
            newTab({}, false);
            return;
        }
        if (!discard())
            return;
        bridge->stop();
        recovery.clear();
        service = DocumentService{};
        disk = {};
        owner = Session{true, true, true};
        lastError = {};
        lastCommand = {};
        canvas->begin();
        canvas->fit();
        canvas->clearViewHistory();
    });
    auto recent = file->addMenu(tr("Open recent"));
    recent->setObjectName("file.recent");
    auto remember = [=](QString path) {
        if (!enableRecovery)
            return;
        auto paths = QSettings().value("recent").toStringList();
        paths.removeAll(path);
        paths.prepend(path);
        QSettings().setValue("recent", paths.mid(0, 10));
    };
    loadFile = [=, this](QString path, bool asTemplate) {
        if (path.isEmpty() || !discard())
            return false;
        auto result = readDrawing(service, path, &disk);
        if (result["error"].toObject()["code"] == "DXF_UNITS") {
            auto units = QInputDialog::getItem(
                this, tr("DXF import"), tr("This file is unitless. One drawing unit represents"),
                {"mm", "cm", "m", "in"}, 0, false);
            if (units.isEmpty())
                return false;
            result = readDrawing(service, path, &disk, units);
        }
        if (!report(result))
            return false;
        recovery.clear();
        bridge->stop();
        owner = Session{true, true, true};
        lastCommand = {};
        if (asTemplate) {
            service.forkDrawing();
            disk = {};
        } else
            remember(QFileInfo(path).absoluteFilePath());
        if (disk.path.isEmpty())
            service.recovered();
        setWindowFilePath(disk.path);
        canvas->begin();
        canvas->fit();
        canvas->clearViewHistory();
        refresh();
        if (result.contains("warning"))
            card->setPlainText(result["warning"].toString());
        return true;
    };
    auto request = [this](QString path, bool asTemplate) {
        if (path.isEmpty())
            return;
        if (newTab)
            newTab(path, asTemplate);
        else
            loadFile(path, asTemplate);
    };
    connect(recent, &QMenu::aboutToShow, this, [=, this] {
        recent->clear();
        for (auto path : QSettings().value("recent").toStringList().mid(0, 10)) {
            auto a = recent->addAction(QString(path).replace("&", "&&"));
            connect(a, &QAction::triggered, this, [=] { request(path, false); });
        }
        if (recent->isEmpty())
            recent->addAction(tr("No recent drawings"))->setEnabled(false);
    });
    action(file, "file.open", tr("Open"), QKeySequence::Open, [=, this] {
        request(QFileDialog::getOpenFileName(this, tr("Open drawing"), {},
                                             tr("Drawing (*.cad2d *.dxf *.svg)")),
                false);
    });
    auto fileAction = [=, this](QString key, QString title, QKeySequence shortcut, auto callback) {
        auto a = file->addAction(title);
        a->setObjectName(key);
        a->setShortcut(shortcut);
        connect(a, &QAction::triggered, this, callback);
    };
    fileAction("file.template", tr("New from template…"), {}, [=, this] {
        request(QFileDialog::getOpenFileName(this, tr("Choose drawing template"), {},
                                             tr("Drawing (*.cad2d)")),
                true);
    });
    fileAction("file.import", tr("Import DXF or SVG…"), {}, [=, this] {
        request(QFileDialog::getOpenFileName(this, tr("Import geometry"), {},
                                             tr("Geometry (*.dxf *.svg)")),
                false);
    });
    saveFile = [=, this](QString path, bool copy) {
        if (path.isEmpty())
            return false;
        if (copy && !disk.path.isEmpty() && QFileInfo(path) == QFileInfo(disk.path))
            return report(error({"FILE_CONFLICT", "copy"}));
        FileRevision other;
        if (!report(saveTracked(service, path, copy ? other : disk)))
            return false;
        if (!copy) {
            setWindowFilePath(disk.path);
            setWindowTitle(tr("CommonsCAD — %1 [*]").arg(QFileInfo(disk.path).fileName()));
            service.saved();
            recovery.clear();
            remember(disk.path);
            refresh();
        }
        return true;
    };
    auto saveAs = [this](bool copy) {
        auto path =
            QFileDialog::getSaveFileName(this, copy ? tr("Save a copy") : tr("Save drawing"),
                                         "Drawing.cad2d", tr("Drawing (*.cad2d)"));
        if (!path.isEmpty() && QFileInfo(path).suffix().isEmpty())
            path += ".cad2d";
        return saveFile(path, copy);
    };
    save = [=, this] { return disk.path.isEmpty() ? saveAs(false) : saveFile(disk.path, false); };
    action(file, "file.save", tr("Save"), QKeySequence::Save, [this] { save(); });
    fileAction("file.saveAs", tr("Save as…"), QKeySequence::SaveAs, [=] { saveAs(false); });
    fileAction("file.copy", tr("Save a copy…"), {}, [=] { saveAs(true); });
    fileAction("file.close", tr("Close drawing"), QKeySequence("Ctrl+W"), [this] {
        if (closeTab)
            closeTab();
        else
            close();
    });
    fileAction("file.closeAll", tr("Close all"), QKeySequence("Ctrl+Shift+W"),
               [this] { window()->close(); });
    if (enableRecovery) {
        auto timer = new QTimer(this);
        auto interval = []() {
            return std::clamp(QSettings().value("recoveryMinutes", 5).toInt(), 1, 60);
        };
        timer->start(interval() * 60000);
        connect(timer, &QTimer::timeout, this, [this] {
            if (!recovery.checkpoint(service))
                statusBar()->showMessage(
                    tr("Recovery snapshot failed. Save the drawing manually."));
        });
        auto configure = file->addAction(tr("Recovery interval…"));
        configure->setObjectName("file.recoveryInterval");
        connect(configure, &QAction::triggered, this, [=, this] {
            bool ok = false;
            auto minutes = QInputDialog::getInt(
                this, tr("Recovery"), tr("Minutes between snapshots"), interval(), 1, 60, 1, &ok);
            if (ok) {
                QSettings().setValue("recoveryMinutes", minutes);
                timer->start(minutes * 60000);
            }
        });
        if (checkSnapshots)
            QTimer::singleShot(0, this, [=, this] {
                if (service.model().dirty() || !disk.path.isEmpty())
                    return;
                for (auto &file : recovery.available()) {
                    auto answer = QMessageBox::question(
                        this, tr("Drawing recovery"),
                        tr("Recover unsaved drawing from %1? Choose No to keep the snapshot for "
                           "later.")
                            .arg(file.lastModified().toString(Qt::ISODate)),
                        QMessageBox::Yes | QMessageBox::No | QMessageBox::Discard, QMessageBox::No);
                    if (answer == QMessageBox::No)
                        continue;
                    auto response = recovery.restore(service, file);
                    if (!report(response))
                        continue;
                    if (answer == QMessageBox::Discard) {
                        recovery.clear();
                        service = DocumentService{};
                        refresh();
                        continue;
                    }
                    canvas->begin();
                    canvas->fit();
                    refresh();
                    break;
                }
            });
    }
    auto chooseLayout = [this](bool all) -> std::optional<Arr> {
        QStringList names;
        for (auto &[name, _] : service.model().drafting().sheets)
            names.append(QString::fromStdString(name));
        if (names.empty())
            return Arr{};
        auto options = QStringList{tr("Model extents")};
        for (auto &key : names)
            options << tr("Sheet · ") + key;
        if (all)
            options << tr("All sheets in name order");
        bool ok = false;
        auto selected =
            QInputDialog::getItem(this, tr("Paper layout"), tr("Source"), options, 0, false, &ok);
        if (!ok)
            return std::nullopt;
        auto i = options.indexOf(selected);
        if (i <= 0)
            return Arr{};
        if (i > names.size())
            return Arr::fromStringList(names);
        return Arr{names[i - 1]};
    };
    auto print = file->addAction(tr("Print preview…"));
    print->setObjectName("file.print");
    print->setShortcut(QKeySequence::Print);
    connect(print, &QAction::triggered, this, [this, chooseLayout] {
        auto choice = chooseLayout(false);
        if (!choice)
            return;
        auto &model = service.model();
        auto rev = model.revision();
        Sheet sheet{{297, 210}, 10, "FIT TO PAGE • NOT TO SCALE", true, false, {}};
        if (choice->empty()) {
            std::optional<Box> extent;
            for (auto &e : model.entities()) {
                if (!model.visible(e) || !model.layers().at(e.layer).printable ||
                    std::holds_alternative<Construction>(e.shape))
                    continue;
                auto box = bounds(e.shape);
                if (!extent)
                    extent = box;
                extent->include(box.low);
                extent->include(box.high);
            }
            if (!extent) {
                QMessageBox::information(this, tr("Print"), tr("No printable geometry."));
                return;
            }
            auto span = extent->high - extent->low;
            sheet.views.push_back(
                {{12, 12},
                 {273, 176},
                 (extent->low + extent->high) * .5,
                 std::min(273. / std::max(span.x, 1.), 176. / std::max(span.y, 1.)),
                 false,
                 {}});
        } else
            sheet = *model.drafting().sheets.at(choice->first().toString().toStdString());
        QPrinter device(QPrinter::HighResolution);
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Print preview"));
        dialog.setObjectName("print.preview");
        dialog.resize(900, 650);
        device.setPageSize(QPageSize(QSizeF(sheet.paper.x, sheet.paper.y), QPageSize::Millimeter,
                                     "Sheet", QPageSize::ExactMatch));
        device.setPageMargins(QMarginsF(), QPageLayout::Millimeter);
        auto column = new QVBoxLayout(&dialog);
        auto preview = new QPrintPreviewWidget(&device, &dialog);
        preview->setAccessibleName(tr("Page preview"));
        column->addWidget(preview);
        auto warning = new QLabel(tr(
            "Viewports clip at their edges. Confirm the printable area of the selected printer."));
        warning->setWordWrap(true);
        column->addWidget(warning);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        auto submit = buttons->addButton(tr("&Print…"), QDialogButtonBox::ActionRole);
        submit->setObjectName("print.submit");
        column->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(preview, &QPrintPreviewWidget::paintRequested, &dialog, [&](QPrinter *printer) {
            QPainter painter(printer);
            if (!painter.isActive())
                return;
            double units = printer->resolution() / 25.4;
            painter.translate((printer->width() - sheet.paper.x * units) / 2,
                              (printer->height() - sheet.paper.y * units) / 2);
            paintSheet(painter, model, sheet, units);
        });
        connect(submit, &QPushButton::clicked, &dialog, [&] {
            QPrintDialog setup(&device, &dialog);
            if (setup.exec() != QDialog::Accepted)
                return;
            if (rev != model.revision()) {
                QMessageBox::warning(&dialog, tr("Drawing changed"),
                                     tr("Reopen preview before printing."));
                dialog.reject();
                return;
            }
            auto area = device.pageRect(QPrinter::Millimeter);
            if (area.width() + .1 < sheet.paper.x - 2 * sheet.margin ||
                area.height() + .1 < sheet.paper.y - 2 * sheet.margin) {
                QMessageBox::warning(&dialog, tr("Clipping risk"),
                                     tr("Printable area is smaller than the sheet inside the "
                                        "margins. Choose a larger page."));
                return;
            }
            preview->print();
            dialog.accept();
        });
        dialog.exec();
    });
    auto exportAction = file->addAction(tr("Export PDF, SVG, PNG or DXF…"));
    exportAction->setObjectName("file.export");
    exportAction->setShortcut(QKeySequence("Ctrl+Shift+P"));
    connect(exportAction, &QAction::triggered, this, [=, this] {
        int rev = service.model().revision();
        bool ok = false;
        auto layouts = chooseLayout(true);
        if (!layouts)
            return;
        ok = !layouts->empty();
        double scale = ok ? 1
                          : QInputDialog::getDouble(this, tr("Plot scale"),
                                                    tr("Paper mm per model mm (1:2 = 0.5)"), 1,
                                                    .001, 100, 4, &ok);
        if (!ok)
            return;
        auto path = QFileDialog::getSaveFileName(
            this, tr("Export"), "Drawing.pdf",
            layouts->empty() ? tr("Drawing (*.pdf *.svg *.png *.dxf)") : tr("Sheets (*.pdf)"));
        if (path.isEmpty())
            return;
        try {
            require(rev == service.model().revision(), "baseRev", "STALE_REVISION");
            auto info = plot(service.model(), path, scale, 150, true, false, 2013, *layouts);
            report({{"ok", true}});
            card->setPlainText(compact(info));
        } catch (Failure f) {
            report(error(f));
        }
    });
    for (bool redo : {false, true}) {
        action(edit, redo ? "history.redo" : "history.undo", redo ? tr("Redo") : tr("Undo"),
               redo ? QKeySequence::Redo : QKeySequence::Undo, [=, this] {
                   if (auto top = service.model().top(redo)) {
                       canvas->begin();
                       send("cad_history", {{"action", redo ? "redo" : "undo"},
                                            {"baseRev", service.model().revision()},
                                            {"undoId", "u" + QString::number(top->id)}});
                   }
               });
    }
    auto openPalette = [=, this](QString initial) {
        auto selected = canvas->selected();
        auto ids = canvas->selection.values();
        ids.sort();
        canvas->begin();
        Palette dialog(
            this, selected, layers->currentText(), service.model().revision(),
            [=, this, &dialog](Obj request) {
                request["doc"] = service.doc();
                request["api"] = 1;
                request["requestId"] = uuid();
                auto reply = service.call(owner, "cad_execute", request);
                if (reply["ok"].toBool() && request["mode"] == "preview")
                    dialog.showPreview(service.model(), owner.preview);
                if (reply["ok"].toBool() && request["mode"] == "commit")
                    lastCommand = {{"command", request["command"]}, {"args", request["args"]}};
                report(reply);
                return reply;
            },
            initial, layerData(service.model().layers()).value(layers->currentText()).toObject(),
            ids, service.model());
        if (initial == "view.define") {
            auto current = canvas->state();
            dialog.findChild<QLineEdit *>("palette.center")
                ->setText(
                    QJsonDocument(current["center"].toArray()).toJson(QJsonDocument::Compact));
            dialog.findChild<QLineEdit *>("palette.pixelsPerMm")
                ->setText(QString::number(current["pixelsPerMm"].toDouble(), 'g', 17));
        }
        dialog.exec();
        owner.preview.clear();
        refresh();
    };
    action(draw, "palette.open", tr("Commands"), QKeySequence("Ctrl+K"), [=] { openPalette({}); });
    auto library = draw->addAction(tr("Symbol library"));
    library->setObjectName("library.open");
    library->setShortcut(QKeySequence("Ctrl+Shift+B"));
    connect(library, &QAction::triggered, this, [=] { openPalette("block.define"); });
    auto advanced = menuBar()->addMenu(tr("&Tools"));
    auto palettes = view->addMenu(tr("Toolbars"));
    palettes->addAction(bar->toggleViewAction());
    QMap<QString, QToolBar *> categories;
    for (auto key :
         {QString("draw"), QString("modify"), QString("annotate"), QString("constraint")}) {
        auto section = addToolBar(key == "draw"       ? tr("Profiles")
                                  : key == "modify"   ? tr("Modify")
                                  : key == "annotate" ? tr("Annotation")
                                                      : tr("Constraints"));
        section->setObjectName("tools." + key);
        section->setAccessibleName(section->windowTitle());
        section->hide();
        palettes->addAction(section->toggleViewAction());
        categories[key] = section;
    }
    for (auto cmd : commands().keys()) {
        auto rule = schema(cmd);
        if (!rule.contains("form"))
            continue;
        auto a = advanced->addAction(rule["form"].toString());
        a->setObjectName(cmd);
        a->setToolTip(rule["instructions"].toString());
        if (auto section = categories.value(cmd.section('.', 0, 0))) {
            section->addAction(a);
            auto button = section->widgetForAction(a);
            button->setObjectName("tool." + cmd);
            button->setAccessibleName(a->text());
            button->setFocusPolicy(Qt::StrongFocus);
        }
        connect(a, &QAction::triggered, this, [=] { openPalette(cmd); });
    }
    for (auto cmd : commands().keys()) {
        if (!cmd.startsWith("draw.") || schema(cmd).contains("form"))
            continue;
        auto rule = schema(cmd);
        auto a = action(draw, cmd,
                        cmd == "draw.point"       ? tr("Point")
                        : cmd == "draw.arc"       ? tr("Arc")
                        : cmd == "draw.line"      ? tr("Line")
                        : cmd == "draw.rectangle" ? tr("Rectangle")
                                                  : tr("Circle"),
                        {}, [=, this] {
                            lastError = {};
                            canvas->begin(cmd);
                            line->setFocus();
                            card->setPlainText(rule["instructions"].toString());
                        });
        a->setToolTip(rule["instructions"].toString());
    }
    action(draw, "polyline.chain", tr("Polyline"), {}, [=] {
        canvas->begin("draw.polyline");
        line->setFocus();
    });
    auto modes = menuBar()->addMenu(tr("&Precision"));
    auto toggle = [&](QString id, QString name, QKeySequence key, bool Canvas::*flag) {
        auto item = modes->addAction(name);
        item->setObjectName(id);
        item->setShortcut(key);
        item->setCheckable(true);
        item->setChecked(canvas->*flag);
        connect(item, &QAction::toggled, this, [=](bool on) {
            canvas->*flag = on;
            refresh();
        });
    };
    toggle("snap.grid", tr("Grid snap"), QKeySequence(Qt::Key_F9), &Canvas::gridSnap);
    toggle("snap.ortho", tr("Ortho"), QKeySequence(Qt::Key_F8), &Canvas::ortho);
    toggle("snap.polar", tr("Polar tracking 45°"), QKeySequence(Qt::Key_F10), &Canvas::polarTrack);
    auto overrides = modes->addMenu(tr("Override next pick"));
    for (auto mode : canvas->modes.keys()) {
        auto key = mode.toLower().remove(' ');
        auto option = modes->addAction(mode);
        option->setObjectName("snap." + key);
        option->setCheckable(true);
        option->setChecked(canvas->modes[mode]);
        connect(option, &QAction::toggled, this, [=](bool on) {
            canvas->modes[mode] = on;
            refresh();
        });
        auto once = overrides->addAction(mode);
        once->setObjectName("override." + key);
        connect(once, &QAction::triggered, this, [=] {
            canvas->overrideMode = mode;
            refresh();
        });
    }
    auto cycle = modes->addAction(tr("Cycle snap or overlapping object"));
    cycle->setObjectName("snap.cycle");
    cycle->setShortcut(Qt::Key_F6);
    connect(cycle, &QAction::triggered, canvas, &Canvas::nextSnap);
    auto aperture = modes->addAction(tr("Pick aperture…"));
    aperture->setObjectName("snap.aperture");
    connect(aperture, &QAction::triggered, this, [=, this] {
        bool ok = false;
        auto n = QInputDialog::getInt(this, tr("Pick aperture"), tr("Logical pixels"),
                                      canvas->aperture, 2, 32, 1, &ok);
        if (ok) {
            canvas->aperture = n;
            refresh();
        }
    });
    auto snap =
        action(draw, "snap.toggle", tr("Snap"), QKeySequence(Qt::Key_F3), [=](bool enabled) {
            canvas->snap = enabled;
            refresh();
            canvas->update();
        });
    snap->setCheckable(true);
    snap->setChecked(true);
    action(draw, "view.fit", tr("Fit"), QKeySequence("Ctrl+0"), [=] { canvas->fit(); });
    auto show = [=](QString text) {
        dock->show();
        dock->raise();
        card->setPlainText(text);
        card->setFocus();
    };
    auto copy = [](Obj data) { QApplication::clipboard()->setText(compact(data)); };
    auto start = [=] { show(guide()); };
    action(help, "automation.open", tr("Automation && integration"), QKeySequence("Ctrl+Shift+A"),
           start);
    action(help, "help.context", tr("What can I do now?"), QKeySequence(Qt::Key_F1),
           [=] { show(state->text() + "\n" + compact(canvas->state())); });
    auto browse = [this](QString selected) {
        QDialog dialog(this);
        dialog.setObjectName("reference");
        dialog.setWindowTitle(tr("Local command and workflow reference"));
        dialog.resize(760, 580);
        auto column = new QVBoxLayout(&dialog);
        auto picker = new QComboBox;
        picker->setObjectName("reference.uri");
        picker->setAccessibleName(tr("Guide resource"));
        picker->setEditable(true);
        picker->setInsertPolicy(QComboBox::NoInsert);
        auto library = resources();
        picker->addItems(library.keys());
        picker->completer()->setFilterMode(Qt::MatchContains);
        auto text = new QPlainTextEdit;
        text->setObjectName("reference.content");
        text->setAccessibleName(tr("Local operating instructions"));
        text->setReadOnly(true);
        text->setTabChangesFocus(true);
        column->addWidget(picker);
        column->addWidget(text);
        auto controls = new QDialogButtonBox(QDialogButtonBox::Close);
        auto copy = controls->addButton(tr("Copy resource"), QDialogButtonBox::ActionRole);
        copy->setObjectName("reference.copy");
        column->addWidget(controls);
        auto display = [&](QString uri) {
            auto valid = library.contains(uri);
            copy->setEnabled(valid);
            text->setPlainText(
                valid ? QString::fromUtf8(QJsonDocument(library.value(uri).toObject()).toJson())
                      : tr("Choose a matching resource."));
        };
        connect(picker, &QComboBox::currentTextChanged, &dialog, display);
        connect(copy, &QPushButton::clicked, &dialog,
                [&] { QApplication::clipboard()->setText(text->toPlainText()); });
        connect(controls, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        picker->setCurrentText(selected);
        display(selected);
        dialog.exec();
    };
    action(help, "guide.browse", tr("Local command and workflow reference"), {},
           [=] { browse("cadapp://guide/start"); });
    button("guide.start", tr("Quick start"), start);
    button("guide.copy", tr("Copy guide"), [] { QApplication::clipboard()->setText(guide()); });
    button("drawing.inspect", tr("Inspect drawing"), [=, this] {
        show(compact(service.call(owner, "cad_query",
                                  {{"api", 1}, {"doc", service.doc()}, {"query", "summary"}})));
    });
    button("state.copy", tr("Copy tool state"), [=] { copy(canvas->state()); });
    button("error.explain", tr("Explain last error"), [=, this] {
        show(lastError.empty() ? tr("No error") : QString::fromUtf8(compact(lastError)));
    });
    button("error.copy", tr("Copy error details"), [=, this] { copy(lastError); });
    button("command.copy", tr("Copy command"), [=, this] {
        if (lastCommand.empty())
            show(tr("Draw an entity first."));
        else {
            auto data = lastCommand;
            if (data.value("command") == "draw.text") {
                auto args = data["args"].toObject();
                args["text"] = "[redacted]";
                data["args"] = args;
            }
            copy(data);
        }
    });
    button("workflow.show", tr("Example workflow"), [=] { browse("cadapp://workflow/plate"); });
    heading(layout, tr("Local connections"));
    auto status = new QLabel;
    status->setObjectName("connection.status");
    status->setWordWrap(true);
    layout->addWidget(status);
    auto badge = new QLabel;
    statusBar()->addPermanentWidget(badge);
    button("connection.start", tr("Connect external tools"), [=] { bridge->listen(); });
    auto details = new QLineEdit;
    details->setObjectName("connection.configuration");
    details->setReadOnly(true);
    details->setAccessibleName(tr("Local MCP configuration"));
    details->setAccessibleDescription(tr("Non-secret launch settings for the active drawing. "
                                         "Select and copy the JSON into an MCP client."));
    details->hide();
    auto config = button("connection.copy", tr("Copy connection configuration"), [=] {
        auto path = QCoreApplication::applicationDirPath() + "/cadapp-mcp";
#ifdef Q_OS_WIN
        path += ".exe";
#endif
        Obj client{{"command", path}, {"args", Arr{"--stdio", "--attach", bridge->endpoint()}}};
        Obj data{{"mcpServers", Obj{{"commonscad", client}}}};
        copy(data);
        details->setText(QString::fromUtf8(compact(data)));
        details->setProperty("endpoint", bridge->endpoint());
        details->show();
        details->setFocus();
        details->selectAll();
    });
    layout->addWidget(details);
    QWidget::setTabOrder(config, details);
    auto inspect =
        button("connection.inspect", tr("Approve inspection"), [=] { bridge->approve(false); });
    auto write = button("connection.edit", tr("Approve inspection and drawing edits"),
                        [=] { bridge->approve(true); });
    auto exportOnce = button("connection.export", tr("Allow one new export"), [=, this] {
        auto id = bridge->connection();
        if (id.isEmpty())
            return;
        auto path = QFileDialog::getSaveFileName(
            this, tr("Allow this client to export the current drawing once"), "Drawing.pdf",
            tr("New export (*.pdf *.svg *.png *.dxf)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty() && !bridge->allowExport(id, path))
            show(tr("Export permission unchanged. Check the connection and choose an unused PDF, "
                    "SVG, PNG or DXF path. Only one grant can be active."));
    });
    button("connection.activity", tr("Review local activity"), [=] {
        auto rows = bridge->activity();
        show(rows.empty() ? tr("No recent requests") : rows.join("\n"));
    });
    button("connection.clear", tr("Clear local activity"), [=] {
        bridge->clearActivity();
        show(tr("No recent requests"));
    });
    auto stop = button("connection.stop", tr("Stop automation"), [=] { bridge->stop(); });
    bridge->status = [=](QString text) {
        if (details->property("endpoint").toString() != bridge->endpoint() ||
            text == tr("Disconnected")) {
            details->clear();
            details->hide();
        }
        status->setText(text);
        badge->setText(text.section(" • ", 0, 1).left(48));
        stop->setEnabled(!bridge->endpoint().isEmpty() || bridge->pending() ||
                         text != tr("Disconnected"));
        exportOnce->setEnabled(!bridge->connection().isEmpty());
        inspect->setEnabled(bridge->pending());
        write->setEnabled(bridge->pending());
        config->setEnabled(!bridge->endpoint().isEmpty());
    };
    installShortcuts(*this, *edit, enableRecovery);
    bridge->edited = refresh;
    bridge->stop();
    refresh();
    card->setPlainText(guide());
    if (enableRecovery) {
        QSettings settings;
        restoreGeometry(settings.value("geometry").toByteArray());
        restoreState(settings.value("panels").toByteArray());
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
            QSettings settings;
            settings.setValue("geometry", saveGeometry());
            settings.setValue("panels", saveState());
        });
        auto reset = view->addAction(tr("Reset workspace"));
        reset->setObjectName("view.reset");
        connect(reset, &QAction::triggered, this, [=, this] {
            for (auto section : categories)
                section->hide();
            bar->show();
            for (auto panel : {listDock, dock}) {
                panel->setFloating(false);
                addDockWidget(panel == dock ? Qt::RightDockWidgetArea : Qt::LeftDockWidgetArea,
                              panel);
                panel->show();
            }
            bar->show();
            addToolBar(Qt::TopToolBarArea, bar);
        });
    }
}
} // namespace cad
