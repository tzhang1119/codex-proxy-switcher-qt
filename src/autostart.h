#pragma once

#include <QString>

// 开机自启动。三个平台各用各的机制：
//   Windows : HKCU\Software\Microsoft\Windows\CurrentVersion\Run
//   macOS   : ~/Library/LaunchAgents/*.plist
//   Linux   : ~/.config/autostart/*.desktop
// 所有实现都以 "--minimized" 参数启动，登录后直接驻留托盘、不弹窗。
namespace AutoStart {

bool isSupported();
bool isEnabled();
bool setEnabled(bool enabled, QString *errorMessage = nullptr);

// 落地位置（注册表路径 / plist 路径 / desktop 文件路径），用于界面提示
QString description();

} // namespace AutoStart