#pragma once

#include <QString>

// 在用户桌面创建指向本程序的快捷方式。失败时通过 errorMessage 返回原因。
bool createDesktopShortcut(QString *errorMessage);

// 供界面提示用的快捷方式落点描述
QString desktopShortcutTarget();