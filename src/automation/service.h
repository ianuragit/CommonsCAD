#pragma once
#include "commands/geometry.h"
#include <QQueue>
#include <QUuid>
namespace cad {
inline QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
struct Session {
    bool inspect = false, edit = false, desktop = false, destructive = false;
    QString id = uuid(), destination, exportPath;
    struct Receipt {
        QByteArray hash;
        Obj outcome;
    };
    QMap<QString, Receipt> receipts;
    QQueue<QString> order;
    std::vector<Entity> preview;
    void revoke() {
        preview.clear();
        inspect = edit = destructive = false;
        destination.clear();
        exportPath.clear();
        receipts.clear();
        order.clear();
    }
};
class DocumentService {
    Document drawing;
    Obj uiState;
    QString handle = "d1", persistent = uuid();
    Obj query(Obj input) const;
    Obj mutate(Session &session, QString tool, Obj input);

  public:
    Obj call(Session &session, QString tool, Obj input);
    const Document &model() const { return drawing; }
    QString doc() const { return handle; }
    Obj native() const;
    Obj load(Obj file);
    void setUiState(Obj state) { uiState = state; }
    void recovered() { drawing.markRecovered(); }
    void saved() { drawing.markSaved(); }
};
} // namespace cad
