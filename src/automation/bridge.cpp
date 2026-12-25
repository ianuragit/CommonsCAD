#include "bridge.h"
#include "endpoint.h"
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
    expiry = QDeadlineTimer(600000);
    peer->write(credential.toUtf8() + "\n");
    status(edit ? tr("Connected • inspect and edit • 10 min")
                : tr("Connected • inspect only • 10 min"));
}
void Bridge::receive() {
    int remaining = 16;
    while (peer && peer->canReadLine()) {
        if (remaining-- == 0) {
            QTimer::singleShot(0, this, &Bridge::receive);
            return;
        }
        auto line = peer->readLine();
        if (line.size() > 1048576)
            return stop();
        auto request = QJsonDocument::fromJson(line).object();
        if (credential.isEmpty() || request["credential"] != credential || expiry.hasExpired() ||
            peer->bytesToWrite() > 1048576 || !request["input"].isObject())
            return stop();
        auto tool = request["tool"].toString();
        auto rev = service.model().revision();
        auto reply = service.call(session, tool, request["input"].toObject());
        peer->write(compact(reply) + "\n");
        if (service.model().revision() != rev)
            edited();
        status(tr("Connected • %1 • %2 • %3")
                   .arg(session.edit ? tr("edit") : tr("inspect"),
                        tools().contains(tool) ? tool : tr("unknown"),
                        reply["ok"].toBool() ? tr("OK") : tr("denied or invalid")));
    }
    if (peer && peer->bytesAvailable() >= peer->readBufferSize())
        stop();
}
} // namespace cad
