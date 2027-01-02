#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

namespace coustom::icons {

QIcon brandMark(int size = 16);
QIcon launcherGrid(const QColor& fg, int size = 24);
QIcon search(const QColor& fg, int size = 15);
QIcon wifi(const QColor& fg, bool connected, bool available, int size = 15);
QIcon ethernet(const QColor& fg, int size = 15);
QIcon volume(const QColor& fg, int percent, bool muted, bool available, int size = 15);
QIcon battery(const QColor& fg, int percent, bool charging, int size = 16);
QIcon brightness(const QColor& fg, int size = 15);
QIcon camera(const QColor& fg, int size = 15);
QIcon sliders(const QColor& fg, int size = 15);
QIcon terminal(int size = 36);
QIcon files(int size = 36);
QIcon browser(int size = 36);
QIcon editor(int size = 36);
QIcon settings(int size = 36);
QIcon code(int size = 36);
QIcon monitor(int size = 36);
QIcon music(int size = 36);
QIcon notes(int size = 36);
QIcon calculator(int size = 36);
QIcon sysinfo(int size = 36);
QIcon installer(int size = 36);
QIcon lock(const QColor& fg, int size = 15);
QIcon sleep(const QColor& fg, int size = 15);
QIcon logout(const QColor& fg, int size = 15);
QIcon restart(const QColor& fg, int size = 15);
QIcon power(const QColor& fg, int size = 15);
QIcon appIcon(const QString& name, const QString& iconName, const QString& category, int size = 36);

}  // namespace coustom::icons
