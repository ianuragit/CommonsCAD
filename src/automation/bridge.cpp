#include "bridge.h"
#include "endpoint.h"
#include "io/grant.h"
#include <QDateTime>
#include <QFileInfo>
namespace cad {
Bridge::Bridge(DocumentService &service, QObject *parent) : QObject(parent), service(service) {
    server.setSocketOptions(QLocalServer::UserAccessOption);
    server.setMaxPendingConnections(1);
    connect(&server, &QLocalServer::newConnection, this, &Bridge::accept);
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &Bridge::stop);
}
void Bridge::listen() {
    stop();
    if (!server.listen(localEndpoint("commonscad-" + uuid()))) {
        status(tr("Cannot listen on local socket"));
        return;
    }
    timer.start(120000);
    status(tr("Waiting for one local client (2 min)"));
}
void Bridge::stop() {
    session.revoke();
    credential.clear();
    timer.stop();
    if (peer) {
        peer->disconnect(this);
        peer->abort();
        peer->deleteLater();
        peer = nullptr;
    }
    server.close();
    status(tr("Disconnected"));
}
void Bridge::accept() {
    auto incoming = server.nextPendingConnection();
    if (!incoming)
        return;
    if (peer) {
        incoming->deleteLater();
        return;
    }
    peer = incoming;
    peer->setReadBufferSize(1049600);
    connect(peer, &QLocalSocket::disconnected, this, &Bridge::stop);
    connect(peer, &QLocalSocket::readyRead, this, &Bridge::receive);
    status(tr("Local client waiting. Approve only an expected connection. Inspection exposes "
              "geometry to the client and potentially its provider."));
}
void Bridge::approve(bool edit) {
    if (!pending())
        return;
    session = Session{true, edit};
    credential = uuid() + uuid();
    timer.start(600000);
    allowance = 120;
    rateWindow = QDeadlineTimer(1000);
    session.expiry = expiry = QDeadlineTimer(600000);
    peer->write(credential.toUtf8() + "\n");
    status(edit ? tr("Connected • inspect and edit • 10 min")
                : tr("Connected • inspect only • 10 min"));
}
bool Bridge::allowExport(const QString &id, const QString &path) {
    if (id.isEmpty() || connection() != id || !session.exportPath.isEmpty())
        return false;
    auto suffix = QFileInfo(path).suffix().toLower();
    if (!QStringList{"pdf", "png", "svg", "dxf"}.contains(suffix))
        return false;
    session.exportPath = newFileGrant(path);
    session.exportPath.expiry = expiry;
    if (session.exportPath.isEmpty())
        return false;
    status(tr("Connected • %1 • one new %2 export")
               .arg(session.edit ? tr("edit") : tr("inspect"), suffix));
    return true;
}
void Bridge::receive() {
    int remaining = 16;
    while (peer && peer->canReadLine()) {
        if (remaining-- == 0) {
            QTimer::singleShot(0, this, &Bridge::receive);
            return;
        }
        if (rateWindow.hasExpired()) {
            allowance = 120;
            rateWindow = QDeadlineTimer(1000);
        }
        if (--allowance < 0)
            return stop();
        auto line = peer->readLine();
        if (line.size() > 1048576)
            return stop();
        auto request = QJsonDocument::fromJson(line).object();
        if (credential.isEmpty() || request["credential"] != credential || expiry.hasExpired() ||
            peer->bytesToWrite() > 1048576 || !request["input"].isObject())
            return stop();
        auto tool = request["tool"].toString();
        auto rev = service.model().revision();
        bool busy = prepare && prepare();
        bool write = tool == "cad_execute" || tool == "cad_batch" || tool == "cad_history" ||
                     tool == "cad_files";
        auto reply = busy && write ? error({"UI_BUSY", "dialog"})
                                   : service.call(session, tool, request["input"].toObject());
        if (busy && write) {
            reply["doc"] = service.doc();
            reply["rev"] = rev;
        }
        auto operation = tools().contains(tool) ? tool : tr("unknown");
        auto outcome = reply["ok"].toBool()
                           ? QStringLiteral("OK")
                           : reply.value("error").toObject().value("code").toString();
        recent.prepend(QDateTime::currentDateTimeUtc().toString(Qt::ISODate) + "  " + operation +
                       "  " + outcome + "  r" + QString::number(service.model().revision()));
        if (recent.size() > 64)
            recent.removeLast();
        peer->write(compact(reply) + "\n");
        if (service.model().revision() != rev)
            edited();
        status(tr("Connected • %1 • %2 • %3")
                   .arg((session.edit ? tr("edit") : tr("inspect")) +
                            (session.exportPath.isEmpty() ? QString{} : tr(" + export")),
                        operation, reply["ok"].toBool() ? tr("OK") : tr("denied or invalid")));
    }
    if (peer && peer->bytesAvailable() >= peer->readBufferSize())
        stop();
}
} // namespace cad
