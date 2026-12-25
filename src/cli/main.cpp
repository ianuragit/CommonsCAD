#include "mcp/protocol.h"
#include <QGuiApplication>
int main(int argc, char **argv) {
#ifdef Q_OS_WIN
    // The native platform supplies the Windows font engine without creating a window.
    qputenv("QT_QPA_PLATFORM", "windows");
#else
    qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
    QGuiApplication app(argc, argv);
    return cad::launch(app.arguments().mid(1), false);
}
