#include "workspace.h"
#include <QtWidgets>
namespace cad {
Workspace::Workspace(bool persistent) : persistent(persistent) {
    setObjectName("workspace.tabs");
    setAccessibleName(tr("Open drawings"));
    setAcceptDrops(true);
    setDocumentMode(true);
    setMovable(true);
    setTabsClosable(true);
    resize(1320, 850);
    if (persistent)
        restoreGeometry(QSettings().value("workspaceGeometry").toByteArray());
    connect(this, &QTabWidget::tabCloseRequested, this, &Workspace::closeDrawing);
    connect(this, &QTabWidget::currentChanged, this, [this](int i) {
        if (active && active != drawing(i)) {
            if (auto stop = active->findChild<QPushButton *>("connection.stop"))
                stop->click();
        }
        active = drawing(i);
        if (active) {
            updateTitle(active);
            active->findChild<QWidget *>("canvas")->setFocus();
        }
    });
    qApp->installEventFilter(this);
}
void Workspace::updateTitle(Window *tab) {
    int i = indexOf(tab);
    if (i < 0)
        return;
    auto path = tab->filePath();
    auto name = path.isEmpty() ? tab->property("untitled").toString() : QFileInfo(path).fileName();
    setTabText(i, QString(name).replace("&", "&&") + (tab->isWindowModified() ? " *" : ""));
    setTabToolTip(i, Qt::convertFromPlainText(path));
    if (i == currentIndex()) {
        setWindowTitle(tr("%1 — CommonsCAD [*]").arg(name));
        setWindowModified(tab->isWindowModified());
    }
}
bool Workspace::openDrawing(const QString &path, bool asTemplate) {
    if (!path.isEmpty() && !asTemplate) {
        for (int i = 0; i < count(); ++i)
            if (!drawing(i)->filePath().isEmpty() &&
                QFileInfo(drawing(i)->filePath()) == QFileInfo(path)) {
                setCurrentIndex(i);
                return true;
            }
    }
    auto tab = new Window(persistent, serial == 0 && path.isEmpty());
    tab->setProperty("untitled", tr("Drawing %1").arg(++serial));
    tab->newTab = [this](QString name, bool fork) { openDrawing(name, fork); };
    tab->closeTab = [this, tab] { closeDrawing(indexOf(tab)); };
    if (!path.isEmpty() && !tab->loadFile(path, asTemplate)) {
        auto message = tab->findChild<QPlainTextEdit *>("automation.instructions")->toPlainText();
        delete tab;
        if (persistent) {
            QMessageBox box(QMessageBox::Warning, tr("Cannot open drawing"), message,
                            QMessageBox::Ok, this);
            box.setTextFormat(Qt::PlainText);
            box.exec();
        }
        return false;
    }
    addTab(tab, QString{});
    setCurrentWidget(tab);
    updateTitle(tab);
    return true;
}
void Workspace::closeDrawing(int index) {
    auto tab = drawing(index);
    if (!tab)
        return;
    setCurrentIndex(index);
    if (!tab->close())
        return;
    removeTab(index);
    tab->deleteLater();
    if (!count())
        openDrawing();
}
void Workspace::closeEvent(QCloseEvent *e) {
    // Keep every tab and recovery lock if the user cancels a later prompt.
    for (int i = 0; i < count(); ++i) {
        if (!drawing(i)->service.model().dirty())
            continue;
        setCurrentIndex(i);
        if (!drawing(i)->discard()) {
            e->ignore();
            return;
        }
    }
    for (int i = 0; i < count(); ++i)
        drawing(i)->recovery.clear();
    if (persistent)
        QSettings().setValue("workspaceGeometry", saveGeometry());
    e->accept();
}
static bool localDrawings(const QMimeData *data) {
    auto files = data->urls();
    if (files.isEmpty() || files.size() > 16)
        return false;
    for (auto &url : files) {
        if (!url.isLocalFile() || !url.host().isEmpty() ||
            !QStringList{"cad2d", "svg", "dxf"}.contains(
                QFileInfo(url.toLocalFile()).suffix().toLower()))
            return false;
    }
    return true;
}
void Workspace::dragEnterEvent(QDragEnterEvent *event) {
    if (localDrawings(event->mimeData()))
        event->acceptProposedAction();
}
void Workspace::dropEvent(QDropEvent *event) {
    if (!localDrawings(event->mimeData()))
        return;
    for (auto &url : event->mimeData()->urls())
        openDrawing(url.toLocalFile());
    event->acceptProposedAction();
}
bool Workspace::eventFilter(QObject *object, QEvent *event) {
    if (object == qApp && event->type() == QEvent::FileOpen) {
        auto path = static_cast<QFileOpenEvent *>(event)->file();
        if (!path.isEmpty())
            return openDrawing(path);
    }
    if (event->type() == QEvent::ModifiedChange || event->type() == QEvent::WindowTitleChange) {
        auto w = qobject_cast<QWidget *>(object);
        if (w && indexOf(w) >= 0)
            updateTitle(static_cast<Window *>(w));
    }
    return false;
}
} // namespace cad
