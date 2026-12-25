#pragma once
#include "service.h"
#include <QDeadlineTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTimer>
#include <functional>
namespace cad {
class Bridge : public QObject {
    QLocalServer server;
    QLocalSocket *peer = nullptr;
    QTimer timer;
    QDeadlineTimer expiry;
    Session session;
    QString credential;
    DocumentService &service;
    void accept();
    void receive();

  public:
    explicit Bridge(DocumentService &service, QObject *parent);
    std::function<void(QString)> status;
    std::function<void()> edited;
    void listen();
    void approve(bool edit);
    void stop();
    QString endpoint() const { return server.serverName().section('/', -1); }
    bool pending() const { return peer && credential.isEmpty(); }
};
} // namespace cad
