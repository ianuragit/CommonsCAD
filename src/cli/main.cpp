#include "mcp/protocol.h"
#include <QGuiApplication>
int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    return cad::launch(app.arguments().mid(1), false);
}
