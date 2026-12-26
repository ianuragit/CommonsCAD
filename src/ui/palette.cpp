#include "palette.h"
#include "commands/drafting.h"
#include "commands/symbols.h"
#include "document/association.h"
#include "render/paint.h"
#include <QPlainTextEdit>
#include <QtWidgets>
namespace cad {
static QString label(QString id) {
    id.replace('.', ' ');
    for (int i = id.size() - 1; i > 0; --i)
        if (id[i].isUpper())
            id.insert(i, ' ');
    id[0] = id.at(0).toUpper();
    return id;
}
Palette::Palette(QWidget *parent, QString selected, QString current, int rev,
                 std::function<Obj(Obj)> callback, QString initial, Obj layerData, QStringList ids,
                 const Document &model)
    : QDialog(parent), selection(selected), layer(current), revision(rev), activeLayer(layerData),
      document(model), selectedIds(ids), run(std::move(callback)) {
    setObjectName("palette");
    setWindowTitle(tr("Command palette"));
    resize(780, 510);
    auto column = new QVBoxLayout(this);
    auto search = new QLineEdit;
    search->setObjectName("palette.search");
    search->setAccessibleName(tr("Find command"));
    search->setPlaceholderText(tr("Find command by name or ID"));
    column->addWidget(search);
    auto row = new QHBoxLayout;
    column->addLayout(row, 1);
    choices = new QListWidget;
    choices->setObjectName("palette.commands");
    choices->setAccessibleName(tr("Available commands"));
    auto left = new QVBoxLayout;
    row->addLayout(left, 1);
    left->addWidget(choices);
    previewImage = new QLabel;
    previewImage->setObjectName("palette.preview");
    previewImage->setAccessibleName(tr("Preview of changed geometry"));
    previewImage->hide();
    left->addWidget(previewImage);
    auto content = new QVBoxLayout;
    row->addLayout(content, 2);
    auto makeLabel = [&](QString id) {
        auto l = new QLabel;
        l->setWordWrap(true);
        l->setTextFormat(Qt::PlainText);
        l->setObjectName(id);
        l->setTextInteractionFlags(Qt::TextSelectableByKeyboard | Qt::TextSelectableByMouse);
        content->addWidget(l);
        return l;
    };
    guide = makeLabel("palette.instructions");
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto container = new QWidget;
    fields = new QFormLayout(container);
    scroll->setWidget(container);
    content->addWidget(scroll, 1);
    report = new QPlainTextEdit;
    report->setObjectName("palette.report");
    report->setAccessibleName(tr("Definitions to remove"));
    report->setReadOnly(true);
    report->hide();
    content->addWidget(report, 1);
    feedback = makeLabel("palette.result");
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto preview = buttons->addButton(tr("Validate and preview"), QDialogButtonBox::ActionRole);
    auto copyHelp = buttons->addButton(tr("Copy help"), QDialogButtonBox::HelpRole);
    copyHelp->setObjectName("palette.copy");
    connect(copyHelp, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(
            guide->text() + "\n" + feedback->text() +
            (report->isVisible() ? "\n" + report->toPlainText() : QString{}));
    });
    auto commit = buttons->addButton(tr("Apply"), QDialogButtonBox::AcceptRole);
    preview->setObjectName("palette.validate");
    commit->setObjectName("palette.apply");
    buttons->button(QDialogButtonBox::Cancel)->setObjectName("palette.cancel");
    column->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(preview, &QPushButton::clicked, this, [this] { apply(true); });
    connect(commit, &QPushButton::clicked, this, [this] { apply(false); });
    for (auto b : buttons->buttons())
        if (auto pb = qobject_cast<QPushButton *>(b))
            pb->setAutoDefault(false);
    auto shortcut = new QShortcut(QKeySequence("Ctrl+Return"), this);
    connect(shortcut, &QShortcut::activated, commit, &QPushButton::click);
    connect(choices, &QListWidget::currentRowChanged, this, [this] { populate(); });
    connect(search, &QLineEdit::textChanged, this, [=, this](QString q) {
        QListWidgetItem *first = nullptr;
        for (int i = 0; i < choices->count(); ++i) {
            auto item = choices->item(i);
            auto id = item->data(Qt::UserRole).toString();
            bool match = id.contains(q, Qt::CaseInsensitive) ||
                         item->text().contains(q, Qt::CaseInsensitive);
            item->setHidden(!match);
            if (match && !first)
                first = item;
        }
        choices->setCurrentItem(first);
        commit->setEnabled(first);
        preview->setEnabled(first);
    });
    auto focus = [this] {
        if (auto field = fields->itemAt(0, QFormLayout::FieldRole)) {
            field->widget()->setFocus();
            if (auto edit = qobject_cast<QLineEdit *>(field->widget()))
                edit->selectAll();
        }
    };
    connect(search, &QLineEdit::returnPressed, this, focus);
    connect(choices, &QListWidget::itemActivated, this, focus);
    for (auto id : commands().keys()) {
        auto item = new QListWidgetItem(label(id), choices);
        item->setData(Qt::UserRole, id);
        item->setToolTip(id);
        if (id == initial)
            choices->setCurrentItem(item);
    }
    if (!choices->currentItem())
        choices->setCurrentRow(0);
    if (initial.isEmpty())
        search->setFocus();
    else
        focus();
}
void Palette::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}
void Palette::populate() {
    while (fields->rowCount())
        fields->removeRow(0);
    previewImage->hide();
    report->hide();
    guide->clear();
    feedback->clear();
    if (!choices->currentItem())
        return;
    auto id = choices->currentItem()->data(Qt::UserRole).toString();
    auto rule = schema(id);
    auto example = rule["example"].toObject()["args"].toObject();
    auto input = rule["inputSchema"].toObject();
    auto props = input["properties"].toObject();
    if (id == "block.capture" || id == "group.set")
        example["ids"] = Arr::fromStringList(selectedIds);
    if (id.startsWith("layer.")) {
        example["name"] = layer;
        for (auto key : props.keys())
            if (activeLayer.contains(key))
                example[key] = activeLayer.value(key);
    }
    if (props.contains("layer"))
        example["layer"] = layer;
    if (props.contains("entity"))
        example["entity"] = selection;
    guide->setText(
        id + "\n" + rule["instructions"].toString() +
        tr("\nEdit example values. Coordinates use [x,y]. Ctrl+Enter applies. Esc cancels."));
    for (auto key : props.keys()) {
        auto prop = props[key].toObject();
        auto val = example.value(key);
        auto type = prop["type"].toString();
        QWidget *field;
        if (type == "boolean") {
            auto checkbox = new QCheckBox;
            checkbox->setChecked(val.toBool());
            field = checkbox;
        } else if (prop.contains("enum")) {
            auto box = new QComboBox;
            for (auto option : prop["enum"].toArray())
                box->addItem(option.toString());
            box->setCurrentText(val.toString());
            field = box;
        } else if (key == "text" || key == "pat") {
            auto edit = new QPlainTextEdit(val.toString());
            edit->setMaximumHeight(80);
            field = edit;
        } else {
            auto edit = new QLineEdit;
            if (val.isObject())
                edit->setText(compact(val.toObject()));
            if (val.isString())
                edit->setText(val.toString());
            if (val.isArray())
                edit->setText(QJsonDocument(val.toArray()).toJson(QJsonDocument::Compact));
            if (val.isDouble())
                edit->setText(QString::number(val.toDouble(), 'g', 17));
            field = edit;
        }
        auto invalidate = [this] {
            report->hide();
            previewImage->hide();
            feedback->clear();
        };
        if (auto edit = qobject_cast<QLineEdit *>(field))
            connect(edit, &QLineEdit::textEdited, this, invalidate);
        if (auto text = qobject_cast<QPlainTextEdit *>(field))
            connect(text, &QPlainTextEdit::textChanged, this, invalidate);
        if (auto check = qobject_cast<QCheckBox *>(field))
            connect(check, &QCheckBox::toggled, this, invalidate);
        if (auto menu = qobject_cast<QComboBox *>(field))
            connect(menu, &QComboBox::currentIndexChanged, this, invalidate);
        field->setObjectName("palette." + key);
        field->setAccessibleName(label(key));
        field->setAccessibleDescription(rule["instructions"].toString());
        field->setProperty("key", key);
        field->setProperty("kind", type);
        field->setProperty("optional", !input.value("required").toArray().contains(key));
        fields->addRow(label(key), field);
        if (auto buddy = qobject_cast<QLabel *>(fields->labelForField(field)))
            buddy->setBuddy(field);
    }
    if (id == "layout.define")
        sheetFields(props["views"].toObject());
    if (id == "constraint.link")
        pointOffsets(props["dimensions"].toObject());
    auto source = [this]() -> const Entity * {
        auto id = findChild<QLineEdit *>("palette.entity");
        return id ? byId(document.entities(), id->text().mid(1).toInt()) : nullptr;
    };
    if (id == "annotate.dimension.baseline" || id == "annotate.dimension.continued") {
        auto combo = new QComboBox;
        combo->setObjectName("palette.chain");
        combo->setAccessibleName(tr("Dimension endpoints"));
        auto vertex = findChild<QLineEdit *>("palette.vertex");
        auto refresh = [=] {
            QSignalBlocker guard(combo);
            combo->clear();
            combo->addItem(tr("Choose vertex pair…"));
            auto e = source();
            auto path = e ? std::get_if<Polyline>(&e->shape) : nullptr;
            if (!path)
                return;
            auto format = [&](size_t i) {
                auto p = path->vertices[i];
                return QString("%1 (%2, %3)").arg(i).arg(p.x, 0, 'g', 10).arg(p.y, 0, 'g', 10);
            };
            for (size_t i = 1; i < path->vertices.size(); ++i)
                combo->addItem(format(id.endsWith("baseline") ? 0 : i - 1) + " → " + format(i));
            combo->setCurrentIndex(std::clamp(vertex->text().toInt(), 0, combo->count() - 1));
        };
        fields->addRow(tr("Dimension endpoints"), combo);
        connect(findChild<QLineEdit *>("palette.entity"), &QLineEdit::textChanged, combo, refresh);
        connect(vertex, &QLineEdit::textChanged, combo, refresh);
        connect(combo, &QComboBox::activated, vertex, [=, this](int i) {
            if (i > 0) {
                vertex->setText(QString::number(i));
                apply(true);
            }
        });
        refresh();
    }
    if (props.contains("style")) {
        auto style = findChild<QLineEdit *>("palette.style");
        bool literal = id == "draw.text" || id == "draw.leader";
        if (id == "modify.annotation") {
            auto item = source();
            if (auto a = item ? std::get_if<Annotation>(&item->shape) : nullptr) {
                literal = a->literal();
                style->setText(compact(presetStyle(*a)));
            }
        }
        if (id == "style.define") {
            auto templates = new QComboBox;
            templates->setObjectName("palette.styleTemplate");
            templates->setAccessibleName(tr("Dimension style starting point"));
            templates->addItem(tr("Custom style"));
            templates->addItem(tr("ISO-inspired metric"), Obj{{"precision", 2},
                                                              {"height", 3.5},
                                                              {"arrow", 2.5},
                                                              {"arrowType", "filled"},
                                                              {"decimalSeparator", "comma"}});
            templates->addItem(tr("ANSI-inspired dual units"), Obj{{"precision", 3},
                                                                   {"height", 3.175},
                                                                   {"arrow", 3.175},
                                                                   {"arrowType", "filled"},
                                                                   {"alternate", true}});
            fields->insertRow(0, tr("Starting point"), templates);
            connect(templates, &QComboBox::activated, style, [=, this](int index) {
                if (index > 0) {
                    style->setText(compact(templates->itemData(index).toJsonObject()));
                    feedback->clear();
                }
            });
        }
        if (!document.drafting().presets.empty()) {
            auto picker = new QComboBox;
            picker->setAccessibleName(tr("Saved annotation styles"));
            picker->setObjectName("palette.styles");
            picker->addItem(tr("Choose saved style…"));
            for (auto &[name, preset] : document.drafting().presets)
                picker->addItem(QString::fromStdString(name), presetStyle(*preset));
            fields->insertRow(0, tr("Saved styles"), picker);
            connect(picker, &QComboBox::activated, this, [=, this](int index) {
                if (index <= 0)
                    return;
                if (auto preset = findChild<QLineEdit *>("palette.preset")) {
                    preset->setText(picker->itemText(index));
                    style->clear();
                } else {
                    auto data = picker->itemData(index).toJsonObject();
                    if (literal)
                        for (auto k : {"tolerance", "decimalSeparator", "precision", "alternate",
                                       "prefix", "suffix", "plus", "minus"})
                            data.remove(k);
                    style->setText(compact(data));
                    if (id == "style.define")
                        findChild<QLineEdit *>("palette.name")->setText(picker->itemText(index));
                }
                previewImage->hide();
                feedback->clear();
            });
        }
        auto editor = new QPushButton(tr("Edit style fields…"));
        editor->setObjectName("palette.editStyle");
        fields->addRow(tr("Presentation"), editor);
        auto definition = props["style"].toObject();
        connect(editor, &QPushButton::clicked, this, [=, this] {
            auto parsed = QJsonDocument::fromJson(style->text().toUtf8());
            if (!style->text().trimmed().isEmpty() && !parsed.isObject()) {
                feedback->setText(
                    tr("Fix the style object or clear it before opening the editor."));
                return;
            }
            QDialog dialog(this);
            dialog.setObjectName("style.editor");
            dialog.setWindowTitle(tr("Annotation style"));
            auto layout = new QVBoxLayout(&dialog);
            layout->addWidget(new QLabel(
                tr("Leave fields blank to inherit defaults. Lengths in mm, rotation in radians.")));
            auto form = new QFormLayout;
            auto scroll = new QScrollArea;
            auto contents = new QWidget;
            contents->setLayout(form);
            scroll->setWidgetResizable(true);
            scroll->setWidget(contents);
            layout->addWidget(scroll);
            dialog.resize(480, 540);
            auto rules = definition["properties"].toObject();
            QMap<QString, QWidget *> controls;
            for (auto key : rules.keys()) {
                if (literal &&
                    QStringList{"tolerance", "decimalSeparator", "precision", "alternate", "plus",
                                "minus", "prefix", "suffix", "override"}
                        .contains(key))
                    continue;
                if (key == "override" && id == "style.define")
                    continue;
                auto val = parsed.object().value(key);
                auto rule = rules[key].toObject();
                QWidget *control;
                if (rule.contains("enum") || rule["type"] == "boolean") {
                    auto combo = new QComboBox;
                    combo->addItem(tr("Inherit"));
                    if (rule["type"] == "boolean") {
                        combo->addItem(tr("Yes"), true);
                        combo->addItem(tr("No"), false);
                    } else
                        for (auto option : rule["enum"].toArray())
                            combo->addItem(option.toString(), option.toVariant());
                    if (!val.isUndefined())
                        combo->setCurrentIndex(combo->findData(val.toVariant()));
                    control = combo;
                } else {
                    auto entry = new QLineEdit(
                        val.isDouble() ? QString::number(val.toDouble(), 'g', 17) : val.toString());
                    if (rule["type"] == "integer")
                        entry->setPlaceholderText(tr("0 to 8"));
                    if (key == "override")
                        entry->setPlaceholderText(tr("Replaces measured text"));
                    control = entry;
                }
                control->setObjectName("style." + key);
                control->setAccessibleName(label(key));
                controls.insert(key, control);
                form->addRow(label(key), control);
            }
            auto warning = new QLabel;
            warning->setTextFormat(Qt::PlainText);
            layout->addWidget(warning);
            auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            layout->addWidget(buttons);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
                Obj data;
                try {
                    for (auto key : controls.keys()) {
                        if (auto box = qobject_cast<QComboBox *>(controls[key])) {
                            if (box->currentIndex() > 0)
                                data[key] = QJsonValue::fromVariant(box->currentData());
                            continue;
                        }
                        auto text = qobject_cast<QLineEdit *>(controls[key])->text();
                        if (text.isEmpty())
                            continue;
                        if (rules[key].toObject()["type"] == "string")
                            data[key] = text;
                        else {
                            bool ok;
                            data[key] = text.toDouble(&ok);
                            require(ok, key);
                        }
                    }
                    validate(data, definition);
                } catch (Failure f) {
                    warning->setText(
                        tr("Check %1. %2")
                            .arg(f.field, error(f)["error"].toObject()["remedy"].toString()));
                    return;
                }
                style->setText(compact(data));
                previewImage->hide();
                feedback->clear();
                dialog.accept();
            });
            dialog.exec();
        });
    }
    if (id == "block.define") {
        auto library = symbols();
        auto box = new QComboBox;
        box->setObjectName("palette.symbol");
        box->setAccessibleName(tr("Symbol library"));
        box->addItem(tr("Custom definition"));
        for (auto key : library.keys()) {
            auto args = library[key].toObject()["args"].toObject();
            box->addItem(args["name"].toString(), args);
        }
        fields->insertRow(0, tr("Symbol library"), box);
        connect(box, &QComboBox::currentIndexChanged, this, [this, box](int index) {
            if (index == 0)
                return;
            auto args = box->currentData().toJsonObject();
            for (QString key : {"name", "base", "members", "attributes"}) {
                auto edit = findChild<QLineEdit *>("palette." + key);
                auto value = args.value(key);
                edit->setText(
                    value.isArray()
                        ? QString::fromUtf8(
                              QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact))
                        : value.toString());
            }
            feedback->clear();
            previewImage->hide();
            DocumentService sample;
            Session session{true, true};
            auto block = Obj{{"command", "block.define"}, {"args", args}};
            auto insert = Obj{
                {"command", "draw.block"},
                {"args",
                 Obj{{"name", args["name"]}, {"position", Arr{0, 0}}, {"scale", 1}, {"angle", 0}}}};
            auto reply = sample.call(session, "cad_batch",
                                     {{"api", 1},
                                      {"doc", "d1"},
                                      {"requestId", "preview"},
                                      {"mode", "commit"},
                                      {"baseRev", 0},
                                      {"commands", Arr{block, insert}}});
            if (reply["ok"].toBool())
                showPreview(sample.model(), sample.model().entities());
        });
    }
}
void Palette::showPreview(const Document &model, const std::vector<Entity> &items) {
    std::optional<Box> box;
    for (auto &e : items) {
        if (!model.layers().contains(e.layer))
            continue;
        auto b = bounds(e.shape);
        if (auto g = std::get_if<Construction>(&e.shape))
            b = Line{g->start, g->end}.bounds();
        if (!box)
            box = b;
        box->include(b.low);
        box->include(b.high);
    }
    if (!box)
        return;
    QPixmap pix(224, 148);
    pix.fill(QColor("#14202c"));
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    auto center = (box->high + box->low) * .5, size = box->high - box->low;
    double zoom = std::min(200 / std::max(1., size.x), 124 / std::max(1., size.y));
    auto origin = QPointF(112 - zoom * center.x, 74 + zoom * center.y);
    for (auto item : items) {
        if (!model.layers().contains(item.layer))
            continue;
        if (auto g = std::get_if<Construction>(&item.shape))
            item.shape = Line{g->start, g->end};
        p.save();
        paintEntity(p, model, item, zoom, origin, false);
        p.restore();
    }
    p.end();
    previewImage->setPixmap(pix);
    previewImage->setAccessibleDescription(tr("%1 affected objects, width %2 mm, height %3 mm")
                                               .arg(items.size())
                                               .arg(size.x)
                                               .arg(size.y));
    previewImage->show();
}
void Palette::apply(bool preview) {
    report->hide();
    previewImage->hide();
    if (!choices->currentItem())
        return;
    Obj args;
    for (int i = 0; i < fields->rowCount(); ++i) {
        auto field = fields->itemAt(i, QFormLayout::FieldRole)->widget();
        auto key = field->property("key").toString(), kind = field->property("kind").toString();
        if (key.isEmpty())
            continue;
        if (auto box = qobject_cast<QCheckBox *>(field))
            args[key] = box->isChecked();
        else if (auto menu = qobject_cast<QComboBox *>(field))
            args[key] = menu->currentText();
        else {
            if (auto multiline = qobject_cast<QPlainTextEdit *>(field)) {
                if (key != "pat" || !multiline->toPlainText().trimmed().isEmpty())
                    args[key] = multiline->toPlainText();
                continue;
            }
            auto text = qobject_cast<QLineEdit *>(field)->text();
            if (field->property("optional").toBool() && text.trimmed().isEmpty())
                continue;
            if (kind == "string" || kind.isEmpty())
                args[key] = text;
            else {
                auto parsed = QJsonDocument::fromJson(("[" + text + "]").toUtf8()).array();
                if (parsed.size() != 1) {
                    feedback->setText(tr("Check %1. Enter one number or array.").arg(key));
                    field->setFocus();
                    return;
                }
                args[key] = parsed.first();
            }
        }
    }
    auto reply = run({{"command", choices->currentItem()->data(Qt::UserRole).toString()},
                      {"args", args},
                      {"baseRev", revision},
                      {"mode", preview ? "preview" : "commit"}});
    if (!reply["ok"].toBool()) {
        auto e = reply["error"].toObject();
        feedback->setText(e["code"].toString() + " " + e["field"].toString() + "\n" +
                          e["remedy"].toString());
        feedback->setFocus();
        return;
    }
    if (preview && reply["data"].toObject().contains("purged")) {
        auto entries = reply["data"].toObject()["purged"].toObject();
        QStringList lines;
        for (auto category : entries.keys())
            for (auto name : entries[category].toArray())
                lines.append(category + "  " + name.toString());
        report->setPlainText(lines.empty() ? tr("No unused definitions.") : lines.join("\n"));
        report->show();
    }
    if (preview)
        feedback->setText(tr("Validated at revision %1. Apply to commit.").arg(revision));
    else
        accept();
}
} // namespace cad
