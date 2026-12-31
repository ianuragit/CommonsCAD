#pragma once
#include "automation/service.h"
#include <QDialog>
#include <functional>
class QListWidget;
class QFormLayout;
class QLabel;
class QPlainTextEdit;
namespace cad {
class Palette : public QDialog {
    QListWidget *choices;
    QFormLayout *fields;
    QPlainTextEdit *report;
    QLabel *guide, *feedback, *previewImage;
    QString selection, layer;
    int revision;
    Obj activeLayer;
    const Document &document;
    QStringList selectedIds;
    std::function<Obj(Obj)> run;
    void populate();
    void sheetFields(Obj rule);
    void pointOffsets(Obj rule);
    void keyPressEvent(QKeyEvent *event) override;
    void apply(bool preview);

  public:
    void showPreview(const Document &model, const std::vector<Entity> &items);
    Palette(QWidget *parent, QString selected, QString layer, int revision,
            std::function<Obj(Obj)> run, QString command, Obj layerData, QStringList ids,
            const Document &model);
};
} // namespace cad
