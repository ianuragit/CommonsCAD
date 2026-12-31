#pragma once
class QMenu;
namespace cad {
class Window;
void installShortcuts(Window &window, QMenu &menu, bool persistent);
} // namespace cad
