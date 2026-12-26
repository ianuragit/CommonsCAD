#pragma once
#include "window.h"
#include <QPointer>
#include <QTabWidget>
namespace cad {
class Workspace final : public QTabWidget {
    bool persistent;
    int serial = 0;
    QPointer<Window> active;
    void closeDrawing(int index);
    void updateTitle(Window *tab);
    void closeEvent(QCloseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

  public:
    explicit Workspace(bool persistent = true);
    bool openDrawing(const QString &path = {}, bool asTemplate = false);
    Window *drawing(int index) const { return static_cast<Window *>(widget(index)); }
};
} // namespace cad
