#pragma once

#include <QList>
#include <QString>

#include "launcher.h"

// 一个代理预设：名称 + 地址 + 端口 + NO_PROXY。
// 多个预设可以并存，界面上用下拉框切换，命令行/托盘也能直接选。
struct ProxyPreset
{
    QString name    = QStringLiteral("默认代理");
    QString scheme  = QStringLiteral("http");  // http / socks5，界面暂不暴露，可在 JSON 里改
    QString host    = QStringLiteral("127.0.0.1");
    int     port    = 7897;
    QString noProxy = QStringLiteral("localhost,127.0.0.1,::1");

    QString     url() const;
    ProxyConfig toConfig() const;
};

// 应用配置。跨平台统一存成 JSON，路径由 QStandardPaths::AppConfigLocation 决定：
//   Windows : %APPDATA%\CodexProxySwitcher\settings.json  （与原版位置一致）
//   macOS   : ~/Library/Application Support/CodexProxySwitcher/settings.json
//   Linux   : ~/.config/CodexProxySwitcher/settings.json
struct AppSettings
{
    AppSettings() { ensureDefaultPreset(); }

    QList<ProxyPreset> presets;
    int  activePreset = 0;

    bool configured      = false;  // 是否已完成首次配置
    bool shortcutOffered = false;  // 是否已提示过创建桌面快捷方式
    bool closeToTray     = true;   // 关闭窗口时最小化到托盘
    int  lastMode        = 1;      // 0=原生 1=代理

    // 手动指定的 Codex 位置（可执行文件或安装目录）；为空表示自动探测
    QString manualCodexPath;

    // 终端启动用的工作目录（Windows 上「启动终端」的 -d 参数）；为空表示用 $HOME
    QString termPath;

    void ensureDefaultPreset();
    const ProxyPreset &active() const;
    ProxyPreset &activeMutable();

    static QString filePath();
    static AppSettings load();
    bool save() const;
};