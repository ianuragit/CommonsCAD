#pragma once
#include "automation/service.h"
#include "io/recovery.h"
#include <QMainWindow>
namespace cad {
class Window : public QMainWindow {
    friend class Workspace;
    std::function<bool()> save;
    std::function<void(QString, bool)> newTab;
    std::function<void()> closeTab;
    Recovery recovery;
    FileRevision disk;
    DocumentService service;
    Session owner{true, true, true};
    Obj lastError, lastCommand;
    bool discard();
    void closeEvent(QCloseEvent *) override;

  public:
    Window(bool enableRecovery = false, bool checkSnapshots = true);
    std::function<bool(QString, bool)> loadFile, saveFile;
    QString filePath() const { return disk.path; }
};
} // namespace cad
