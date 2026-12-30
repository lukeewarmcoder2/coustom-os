#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

namespace coustom::icons {

QIcon brandMark(int size = 16);
QIcon launcherGrid(const QColor& fg, int size = 22);
QIcon search(const QColor& fg, int size = 15);
QIcon wifi(const QColor& fg, bool connected, bool available, int size = 15);
QIcon ethernet(const QColor& fg, int size = 15);
QIcon volume(const QColor& fg, int percent, bool muted, bool available, int size = 15);
QIcon battery(const QColor& fg, int percent, bool charging, int size = 16);
QIcon terminal(int size = 28);
QIcon files(int size = 28);
QIcon settings(int size = 28);
QIcon lock(const QColor& fg, int size = 15);
QIcon sleep(const QColor& fg, int size = 15);
QIcon logout(const QColor& fg, int size = 15);
QIcon restart(const QColor& fg, int size = 15);
QIcon power(const QColor& fg, int size = 15);
QIcon appBadge(const QString& name, const QString& category, int size = 34);

}  // namespace coustom::icons
