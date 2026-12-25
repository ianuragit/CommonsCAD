#include "ui/window.h"
#include <QApplication>
#include <QTimer>
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("CommonsCAD");
    cad::Window window(!app.arguments().contains("--smoke"));
    window.show();
    if (app.arguments().contains("--smoke"))
        QTimer::singleShot(300, &app, &QCoreApplication::quit);
    return app.exec();
}
