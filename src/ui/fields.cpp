#include "commands/drafting.h"
#include "palette.h"
#include <QtWidgets>
namespace cad {
static QString json(Arr value) {
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}
static double number(QLineEdit *input) {
    bool ok;
    double value = input->text().trimmed().toDouble(&ok);
    require(ok && std::isfinite(value), input->accessibleName());
    return value;
}
static QLineEdit *coordinate(QFormLayout *form, QString key, QString title, Value value) {
    auto edit = new QLineEdit;
    edit->setObjectName(key);
    edit->setAccessibleName(title);
    if (value.isDouble())
        edit->setText(QString::number(value.toDouble(), 'g', 17));
    form->addRow(title, edit);
    return edit;
}
void Palette::pointOffsets(Obj rule) {
    auto edit = findChild<QLineEdit *>("palette.dimensions");
    auto other = findChild<QLineEdit *>("palette.other");
    auto kind = findChild<QComboBox *>("palette.kind");
    if (selectedIds.size() == 2) {
        auto target = findChild<QLineEdit *>("palette.entity");
        target->setText(selectedIds.first());
        other->setText(selectedIds.last());
    }
    auto button = new QPushButton(tr("Edit point offsets…"));
    button->setAccessibleName(button->text());
    button->setObjectName("palette.offsets");
    fields->addRow(tr("Driving dimensions"), button);
    connect(button, &QPushButton::clicked, this, [=, this] {
        auto input = QJsonDocument::fromJson(edit->text().toUtf8());
        if (!edit->text().trimmed().isEmpty() && !input.isObject()) {
            feedback->setText(tr("Fix the dimensions object or clear it first."));
            return;
        }
        QDialog dialog(this);
        dialog.setObjectName("offsets.editor");
        dialog.setWindowTitle(tr("Point offsets"));
        auto form = new QFormLayout(&dialog);
        form->addRow(new QLabel(tr("From Other to Entity. Leave unconstrained fields blank.")));
        QMap<QString, QLineEdit *> inputs;
        for (auto key : rule.value("properties").toObject().keys()) {
            auto label = key == "angle"       ? tr("Angle (radians)")
                         : key == "length"    ? tr("Distance (mm)")
                         : key == "distanceX" ? tr("Signed X (mm)")
                                              : tr("Signed Y (mm)");
            inputs[key] = coordinate(form, "offset." + key, label, input.object().value(key));
        }
        auto warning = new QLabel;
        warning->setTextFormat(Qt::PlainText);
        form->addRow(warning);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            Obj data;
            try {
                for (auto key : inputs.keys())
                    if (!inputs[key]->text().trimmed().isEmpty())
                        data[key] = number(inputs[key]);
                require(!data.isEmpty(), "dimensions");
                validate(data, rule);
            } catch (Failure f) {
                warning->setText(tr("Check %1").arg(f.field));
                return;
            }
            kind->setCurrentText("offset");
            edit->setText(compact(data));
            dialog.accept();
        });
        if (dialog.exec())
            apply(true);
    });
}
void Palette::sheetFields(Obj rule) {
    auto field = [this](QString key) { return findChild<QLineEdit *>("palette." + key); };
    auto views = field("views");
    auto paper = field("paper");
    auto picker = new QComboBox;
    picker->setObjectName("palette.sheets");
    picker->setAccessibleName(tr("Saved paper layouts"));
    picker->addItem(tr("Load layout…"));
    for (auto &[name, sheet] : document.drafting().sheets)
        picker->addItem(QString::fromStdString(name), sheetData(name, *sheet));
    fields->insertRow(0, tr("Saved sheets"), picker);
    connect(picker, &QComboBox::activated, this, [=, this](int index) {
        if (!index)
            return;
        auto data = picker->itemData(index).toJsonObject();
        for (auto key : data.keys()) {
            auto value = data[key].toVariant();
            if (data[key].isBool())
                findChild<QCheckBox *>("palette." + key)->setChecked(value.toBool());
            else
                field(key)->setText(data[key].isArray() ? json(data[key].toArray())
                                    : data[key].isDouble()
                                        ? QString::number(value.toDouble(), 'g', 17)
                                        : value.toString());
        }
        feedback->clear();
        previewImage->hide();
    });
    auto sizes = new QComboBox;
    sizes->setAccessibleName(tr("Paper format and orientation"));
    sizes->setObjectName("palette.paperFormat");
    sizes->addItem(tr("Custom dimensions"));
    auto format = [&](QString name, double w, double h) {
        sizes->addItem(name + tr(" portrait"), json({w, h}));
        sizes->addItem(name + tr(" landscape"), json({h, w}));
    };
    format("A0", 841, 1189);
    format("A1", 594, 841);
    format("A2", 420, 594);
    format("A3", 297, 420);
    format("A4", 210, 297);
    format("A5", 148, 210);
    format("Letter", 215.9, 279.4);
    format("Legal", 215.9, 355.6);
    fields->insertRow(1, tr("Paper size"), sizes);
    connect(sizes, &QComboBox::activated, paper, [=](int i) {
        if (i)
            paper->setText(sizes->itemData(i).toString());
    });
    connect(paper, &QLineEdit::textChanged, sizes, [=, this](QString value) {
        sizes->setCurrentIndex(std::max(0, sizes->findData(value)));
        feedback->clear();
    });
    auto open = new QPushButton(tr("Edit viewports…"));
    open->setObjectName("palette.viewports");
    open->setAccessibleName(open->text());
    fields->addRow(tr("Sheet contents"), open);
    connect(open, &QPushButton::clicked, this, [=, this] {
        auto input = QJsonDocument::fromJson(views->text().toUtf8());
        try {
            validate(input.array(), rule);
        } catch (Failure f) {
            feedback->setText(tr("Fix the views array before editing. Check %1").arg(f.field));
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Model viewports"));
        dialog.setObjectName("viewports.editor");
        auto column = new QVBoxLayout(&dialog);
        auto tabs = new QTabWidget;
        tabs->setObjectName("viewports.tabs");
        tabs->setAccessibleName(tr("Viewport number"));
        column->addWidget(tabs);
        auto row = new QHBoxLayout;
        column->addLayout(row);
        auto add = new QPushButton(tr("Add viewport"));
        add->setObjectName("viewports.add");
        auto remove = new QPushButton(tr("Remove last"));
        remove->setObjectName("viewports.remove");
        row->addWidget(add);
        row->addWidget(remove);
        auto update = [&] {
            add->setEnabled(tabs->count() < 8);
            remove->setEnabled(tabs->count() > 1);
        };
        auto append = [&](Obj data) {
            auto page = new QWidget;
            auto form = new QFormLayout(page);
            auto pair = [&](QString key, QString x, QString y) {
                auto points = data[key].toArray();
                coordinate(form, "viewport." + key + "X", x, points.at(0));
                coordinate(form, "viewport." + key + "Y", y, points.at(1));
            };
            pair("corner", tr("Left (mm)"), tr("Top (mm)"));
            pair("size", tr("Width (mm)"), tr("Height (mm)"));
            pair("center", tr("Model X (mm)"), tr("Model Y (mm)"));
            auto scale = coordinate(form, "viewport.scale", tr("Paper / model"), data["scale"]);
            auto presets = new QComboBox;
            presets->setAccessibleName(tr("Standard scale"));
            presets->addItem(tr("Custom ratio"));
            for (int n : {1, 2, 5, 10, 20, 50, 100})
                presets->addItem("1:" + QString::number(n), 1.0 / n);
            form->addRow(tr("Scale"), presets);
            connect(presets, &QComboBox::activated, scale, [=](int i) {
                if (i)
                    scale->setText(QString::number(presets->itemData(i).toDouble(), 'g', 17));
            });
            connect(scale, &QLineEdit::textEdited, presets, [=] { presets->setCurrentIndex(0); });
            auto locked = new QCheckBox(tr("Lock scale on commit"));
            locked->setObjectName("viewport.locked");
            locked->setChecked(data["locked"].toBool());
            form->addRow(locked);
            auto layers = new QListWidget;
            layers->setAccessibleName(tr("Hidden layers"));
            layers->setMaximumHeight(100);
            auto hidden = data["hidden"].toArray();
            for (auto &name : document.drafting().order) {
                auto id = QString::fromStdString(name);
                auto item = new QListWidgetItem(id, layers);
                item->setCheckState(hidden.contains(id) ? Qt::Checked : Qt::Unchecked);
            }
            form->addRow(tr("Hide layers"), layers);
            tabs->setCurrentIndex(tabs->addTab(page, tr("View %1").arg(tabs->count() + 1)));
            update();
        };
        for (auto view : input.array())
            append(view.toObject());
        tabs->setCurrentIndex(0);
        connect(add, &QPushButton::clicked, &dialog, [&] {
            append({{"corner", Arr{12, 12}},
                    {"size", Arr{60, 40}},
                    {"center", Arr{0, 0}},
                    {"scale", 1}});
        });
        connect(remove, &QPushButton::clicked, &dialog, [&] {
            auto last = tabs->widget(tabs->count() - 1);
            tabs->removeTab(tabs->count() - 1);
            delete last;
            update();
        });
        auto error = new QLabel;
        error->setTextFormat(Qt::PlainText);
        column->addWidget(error);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        column->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            Arr all;
            try {
                for (int i = 0; i < tabs->count(); i++) {
                    auto page = tabs->widget(i);
                    auto read = [&](QString name) {
                        return number(page->findChild<QLineEdit *>("viewport." + name));
                    };
                    Obj view;
                    for (QString key : {"corner", "size", "center"})
                        view[key] = Arr{read(key + "X"), read(key + "Y")};
                    view["scale"] = read("scale");
                    view["locked"] = page->findChild<QCheckBox *>()->isChecked();
                    Arr hidden;
                    auto layers = page->findChild<QListWidget *>();
                    for (int j = 0; j < layers->count(); j++)
                        if (layers->item(j)->checkState() == Qt::Checked)
                            hidden.append(layers->item(j)->text());
                    view["hidden"] = hidden;
                    validate(view, rule.value("items").toObject());
                    all.append(view);
                }
                validate(all, rule);
            } catch (Failure f) {
                tabs->setCurrentIndex(int(all.size()));
                error->setText(tr("Check %1").arg(f.field));
                return;
            }
            views->setText(json(all));
            dialog.accept();
        });
        if (dialog.exec())
            apply(true);
    });
}
} // namespace cad
