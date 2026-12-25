#pragma once
#include "automation/service.h"
#include "io/recovery.h"
#include <QMainWindow>
namespace cad {
class Window : public QMainWindow {
    Recovery recovery;
    FileRevision disk;
    DocumentService service;
    Session owner{true, true, true};
    Obj lastError, lastCommand;
    bool discard();
    void closeEvent(QCloseEvent *) override;

  public:
    Window(bool enableRecovery = false);
};
} // namespace cad
