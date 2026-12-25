#include "ui/workspace.h"
#include <QApplication>
#include <QTimer>
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("CommonsCAD");
    auto files = app.arguments().mid(1);
    bool smoke = files.removeAll("--smoke") > 0;
    cad::Workspace workspace(!smoke);
    for (const auto &path : files)
        if (!workspace.openDrawing(path) && smoke)
            return 2;
    if (!workspace.count())
        workspace.openDrawing();
    workspace.show();
    if (smoke)
        QTimer::singleShot(300, &app, [&app] { app.exit(0); });
    return app.exec();
}
