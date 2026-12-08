#pragma once

#include <QString>
#include <QStringList>

enum class LaunchMode { Native, Proxy };

struct ProxyConfig
{
    QString scheme  = QStringLiteral("http");
    QString host    = QStringLiteral("127.0.0.1");
    int     port    = 0;
    QString noProxy = QStringLiteral("localhost,127.0.0.1,::1");

    QString url() const
    {
        QString s = scheme.trimmed();
        if (s.isEmpty())
            s = QStringLiteral("http");
        QString h = host.trimmed();
        if (h.isEmpty())
            h = QStringLiteral("127.0.0.1");
        return QStringLiteral("%1://%2:%3").arg(s, h).arg(port);
    }
};

struct LaunchResult
{
    bool        ok = false;
    QString     message;
    QStringList log;
};

// 平台启动后端接口。
// 三个平台的关键差异并不在界面，而在“如何让被启动的 Codex 进程带上代理环境变量”：
//   Windows : Codex 是 MSIX 商店应用，激活接口不接受环境块 → 临时写用户级环境变量再恢复
//   macOS   : Codex 是普通 .app → 直接用 env(1) 前缀启动包内可执行文件
//   Linux   : 官方只有 CLI → 在终端里以导出环境变量的方式启动 codex
class PlatformLauncher
{
public:
    virtual ~PlatformLauncher() = default;

    virtual QString platformName() const = 0;

    // 手动指定 Codex 位置（可执行文件或安装目录）。传空字符串恢复自动探测。
    // 设置后 refreshTarget() 会优先使用它。
    virtual void setManualTarget(const QString &path) = 0;
    virtual QString manualTarget() const = 0;

    // 重新探测目标（Codex 安装位置 / CLI 路径）。可能较慢，建议放到工作线程里调。
    virtual bool refreshTarget() = 0;

    // 供界面展示的目标描述，例如 AUMID、.app 路径或 codex 可执行文件路径。
    virtual QString targetDescription() const = 0;

    // 是否检测到可用的启动目标
    virtual bool targetAvailable() const = 0;

    // 执行启动。Windows 下内部会有 1~2 秒的“注入窗口”，建议放到工作线程里调。
    virtual LaunchResult launch(LaunchMode mode, const ProxyConfig &cfg) = 0;
};

PlatformLauncher *createPlatformLauncher();