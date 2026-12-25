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
    QStringList recent;
    QDeadlineTimer rateWindow;
    int allowance = 0;
    void accept();
    void receive();

  public:
    explicit Bridge(DocumentService &service, QObject *parent);
    std::function<void(QString)> status;
    std::function<void()> edited;
    std::function<bool()> prepare;
    void listen();
    void approve(bool edit);
    void stop();
    QString connection() const {
        return peer && !credential.isEmpty() && !expiry.hasExpired() ? session.id : QString{};
    }
    bool allowExport(const QString &id, const QString &path);
    QStringList activity() const { return recent; }
    void clearActivity() { recent.clear(); }
    QString endpoint() const { return server.serverName().section('/', -1); }
    bool pending() const { return peer && credential.isEmpty(); }
};
} // namespace cad
