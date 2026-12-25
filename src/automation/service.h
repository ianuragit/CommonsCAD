#pragma once
#include "commands/geometry.h"
#include "io/grant.h"
#include <QQueue>
#include <QUuid>
#include <functional>
namespace cad {
inline QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
struct Session {
    bool inspect = false, edit = false, desktop = false, destructive = false;
    QString id = uuid();
    FileTarget destination, exportPath;
    QDeadlineTimer expiry{QDeadlineTimer::Forever};
    std::shared_ptr<std::atomic_bool> cancellation;
    std::function<void(int, int)> progress;
    std::function<bool()> confirmCommit;
    void beforeCommit() const {
        checkpoint();
        require(!confirmCommit || confirmCommit(), "request", "CANCELLED");
        checkpoint();
    }
    void checkpoint() const {
        require(!expiry.hasExpired(), "connection", "PERMISSION_DENIED");
        require(!cancellation || !cancellation->load(), "request", "CANCELLED");
    }
    struct Receipt {
        QByteArray hash;
        Obj outcome;
    };
    QMap<QString, Receipt> receipts;
    QQueue<QString> order;
    std::vector<Entity> preview;
    void revoke() {
        preview.clear();
        inspect = edit = destructive = desktop = false;
        destination.clear();
        exportPath.clear();
        receipts.clear();
        order.clear();
    }
};
class DocumentService {
    Document drawing;
    Obj uiState;
    // Keep only minimal outcomes, never file paths, geometry or previous permissions.
    QMap<QString, Obj> outcomes;
    QQueue<QString> outcomeKeys;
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
    void forkDrawing() {
        persistent = uuid();
        handle = uuid();
    }
    void recovered() { drawing.markRecovered(); }
    void saved() { drawing.markSaved(); }
};
} // namespace cad
