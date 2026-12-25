#include "mcp/protocol.h"
#include <QGuiApplication>
int main(int argc, char **argv) {
#ifdef Q_OS_WIN
    // Qt 6.8 DirectWrite has no filename for an in-memory font. GDI supplies
    // the face identity QPdfWriter needs to subset it as searchable text.
    qputenv("QT_QPA_PLATFORM", "windows:fontengine=gdi,nodirectwrite");
#else
    qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
    QGuiApplication app(argc, argv);
    return cad::launch(app.arguments().mid(1), false);
}
