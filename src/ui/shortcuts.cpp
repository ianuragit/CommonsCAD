#include "shortcuts.h"
#include "window.h"
#include <QtWidgets>
namespace cad {
namespace {
using Tools = QMap<QString, QAction *>;
QString conflict(Window &window, QAction *action, const QKeySequence &key) {
    if (key.isEmpty())
        return {};
    const auto combo = key[0];
    const auto code = combo.key();
    const auto mods = combo.keyboardModifiers();
    if (key.count() != 1 ||
        !((mods == Qt::NoModifier && code >= Qt::Key_F2 && code <= Qt::Key_F12) ||
          (mods == (Qt::ControlModifier | Qt::ShiftModifier) && code >= Qt::Key_A &&
           code <= Qt::Key_Z)))
        return QObject::tr("Use F2–F12 or Ctrl+Shift with a letter (Command+Shift on Mac).");
    // Text widgets can own shortcuts without publishing QAction objects.
    for (auto standard :
         {QKeySequence::Copy, QKeySequence::Paste, QKeySequence::Cut, QKeySequence::SelectAll,
          QKeySequence::Redo, QKeySequence::Undo, QKeySequence::Quit})
        if (QKeySequence::keyBindings(standard).contains(key))
            return QObject::tr("Reserved for standard editing or application controls.");
    for (auto other : window.findChildren<QAction *>())
        if (other != action && other->shortcuts().contains(key))
            return QObject::tr("Already assigned to %1.").arg(other->text());
    for (auto other : window.findChildren<QShortcut *>())
        if (other->keys().contains(key))
            return QObject::tr("Already assigned to a workspace shortcut.");
    return {};
}
} // namespace

void installShortcuts(Window &window, QMenu &menu, bool persistent) {
    Tools tools;
    for (auto a : window.findChildren<QAction *>()) {
        auto id = a->objectName();
        if (a->shortcut().isEmpty() &&
            (id.startsWith("draw.") || id.startsWith("modify.") || id.startsWith("annotate.") ||
             id.startsWith("constraint.") || id == "polyline.chain"))
            tools.insert(id, a);
    }
    if (persistent) {
        QSettings settings;
        settings.beginGroup("shortcuts");
        for (const auto &id : settings.childKeys()) {
            if (!tools.contains(id))
                continue;
            auto key =
                QKeySequence::fromString(settings.value(id).toString(), QKeySequence::PortableText);
            if (conflict(window, tools[id], key).isEmpty())
                tools[id]->setShortcut(key);
        }
    }
    auto edit = menu.addAction(QObject::tr("Drafting shortcuts…"));
    edit->setObjectName("shortcuts.edit");
    QObject::connect(edit, &QAction::triggered, &window, [&window, tools, persistent] {
        QDialog dialog(&window);
        dialog.setWindowTitle(QObject::tr("Drafting shortcuts"));
        dialog.setObjectName("shortcuts.editor");
        auto form = new QFormLayout(&dialog);
        auto commands = new QComboBox;
        commands->setObjectName("shortcuts.command");
        commands->setAccessibleName(QObject::tr("Drafting tool"));
        for (auto it = tools.begin(); it != tools.end(); ++it)
            commands->addItem(it.value()->text() + "   " + it.key(), it.key());
        form->addRow(QObject::tr("Tool"), commands);
        auto input = new QKeySequenceEdit;
        input->setObjectName("shortcuts.key");
        input->setAccessibleName(QObject::tr("Tool shortcut"));
        input->setMaximumSequenceLength(1);
        input->setClearButtonEnabled(true);
        form->addRow(QObject::tr("Shortcut"), input);
        auto hint = new QLabel;
        hint->setObjectName("shortcuts.status");
        hint->setTextFormat(Qt::PlainText);
        hint->setWordWrap(true);
        form->addRow(hint);
        auto select = [&] {
            input->setKeySequence(tools.value(commands->currentData().toString())->shortcut());
            hint->setText(QObject::tr("Press F2–F12 or Ctrl+Shift and a letter (Command+Shift on "
                                      "Mac). Clear the field to unassign."));
        };
        QObject::connect(commands, &QComboBox::currentIndexChanged, &dialog, select);
        select();
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            auto id = commands->currentData().toString();
            auto key = input->keySequence();
            auto error = conflict(window, tools.value(id), key);
            if (!error.isEmpty()) {
                hint->setText(error);
                return;
            }
            tools.value(id)->setShortcut(key);
            for (auto tab : window.window()->findChildren<QMainWindow *>())
                if (auto other = tab->findChild<QAction *>(id))
                    other->setShortcut(key);
            if (persistent)
                QSettings().setValue("shortcuts/" + id, key.toString(QKeySequence::PortableText));
            dialog.accept();
        });
        dialog.exec();
    });
}
} // namespace cad
