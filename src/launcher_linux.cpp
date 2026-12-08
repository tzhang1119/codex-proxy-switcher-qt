#include <QtGlobal>

#if defined(Q_OS_LINUX)

#include "launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QStringList>

namespace {

QStringList terminalCandidates()
{
    QStringList list;

    const QString fromEnv = qEnvironmentVariable("TERMINAL").trimmed();
    if (!fromEnv.isEmpty())
        list << fromEnv;

    list << QStringLiteral("x-terminal-emulator")
         << QStringLiteral("gnome-terminal")
         << QStringLiteral("konsole")
         << QStringLiteral("xfce4-terminal")
         << QStringLiteral("tilix")
         << QStringLiteral("alacritty")
         << QStringLiteral("kitty")
         << QStringLiteral("xterm");

    return list;
}

// 各家终端传“要执行的命令”的写法不统一，这里按名字归一
QStringList terminalArgs(const QString &terminal, const QString &scriptPath)
{
    const QString name = QFileInfo(terminal).fileName();

    if (name.contains(QStringLiteral("gnome-terminal")) || name.contains(QStringLiteral("tilix")))
        return {QStringLiteral("--"), scriptPath};

    if (name.contains(QStringLiteral("xfce4-terminal")))
        return {QStringLiteral("-x"), scriptPath};

    return {QStringLiteral("-e"), scriptPath};
}

class LinuxLauncher : public PlatformLauncher
{
public:
    QString platformName() const override { return QStringLiteral("Linux"); }

    bool refreshTarget() override
    {
        m_cli.clear();

        // 手动指定优先：接受 codex 可执行文件，或包含它的目录
        if (!m_manual.isEmpty()) {
            const QFileInfo fi(m_manual);
            if (fi.isFile() && fi.isExecutable()) {
                m_cli = fi.absoluteFilePath();
                m_description = QStringLiteral("%1（手动指定，将在终端中启动）").arg(m_cli);
                return true;
            }
            if (fi.isDir()) {
                const QDir dir(fi.absoluteFilePath());
                for (const QString &candidate : {QStringLiteral("codex"), QStringLiteral("bin/codex")}) {
                    const QString path = dir.absoluteFilePath(candidate);
                    if (QFileInfo(path).isExecutable()) {
                        m_cli = path;
                        m_description = QStringLiteral("%1（手动指定，将在终端中启动）").arg(m_cli);
                        return true;
                    }
                }
            }
            m_description = QStringLiteral("手动指定的路径无效：%1").arg(m_manual);
            return false;
        }

        m_cli = QStandardPaths::findExecutable(QStringLiteral("codex"));

        if (!m_cli.isEmpty()) {
            m_description = QStringLiteral("%1（CLI，将在终端中启动）").arg(m_cli);
            return true;
        }

        m_description = QStringLiteral("未在 PATH 中找到 codex，请先安装 Codex CLI");
        return false;
    }

    QString targetDescription() const override { return m_description; }
    bool targetAvailable() const override { return !m_cli.isEmpty(); }

    void setManualTarget(const QString &path) override { m_manual = path.trimmed(); }
    QString manualTarget() const override { return m_manual; }

    LaunchResult launch(LaunchMode mode, const ProxyConfig &cfg) override
    {
        LaunchResult r;

        if (!targetAvailable())
            refreshTarget();
        if (!targetAvailable()) {
            r.message = QStringLiteral("未检测到 codex 命令，无法启动");
            return r;
        }

        const bool useProxy = (mode == LaunchMode::Proxy);
        if (useProxy && (cfg.port < 1 || cfg.port > 65535)) {
            r.message = QStringLiteral("代理端口无效：%1").arg(cfg.port);
            return r;
        }

        QString terminal;
        for (const QString &c : terminalCandidates()) {
            const QString resolved = QStandardPaths::findExecutable(c);
            if (!resolved.isEmpty()) {
                terminal = resolved;
                break;
            }
        }
        if (terminal.isEmpty()) {
            r.message = QStringLiteral("未找到可用终端，请手动在终端里运行 codex");
            return r;
        }

        // 生成启动脚本：导出代理变量后 exec codex
        const QString scriptPath =
            QDir::temp().absoluteFilePath(QStringLiteral("codex-proxy-switcher-launch.sh"));

        QString script = QStringLiteral("#!/bin/sh\n");
        script += QStringLiteral("cd \"$HOME\"\n");
        if (useProxy) {
            script += QStringLiteral("export HTTP_PROXY=\"%1\"\n").arg(cfg.url());
            script += QStringLiteral("export HTTPS_PROXY=\"%1\"\n").arg(cfg.url());
            script += QStringLiteral("export ALL_PROXY=\"%1\"\n").arg(cfg.url());
            script += QStringLiteral("export NO_PROXY=\"%1\"\n").arg(cfg.noProxy);
        }
        script += QStringLiteral("exec \"%1\" \"$@\"\n").arg(m_cli);
        script += QStringLiteral("printf '\\n[codex 已退出，按回车关闭]'\nread _\n");

        QFile f(scriptPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            r.message = QStringLiteral("无法写入临时启动脚本：%1").arg(scriptPath);
            return r;
        }
        f.write(script.toUtf8());
        f.close();
        QFile::setPermissions(scriptPath,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

        const QStringList args = terminalArgs(terminal, scriptPath);
        if (!QProcess::startDetached(terminal, args)) {
            r.message = QStringLiteral("启动终端失败：%1").arg(terminal);
            return r;
        }

        r.ok = true;
        r.message = useProxy ? QStringLiteral("已在终端中以代理模式启动 codex")
                             : QStringLiteral("已在终端中以原生模式启动 codex");
        r.log << QStringLiteral("终端：%1").arg(terminal);
        r.log << QStringLiteral("目标：%1").arg(m_cli);
        if (useProxy)
            r.log << QStringLiteral("已注入 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY = %1").arg(cfg.url());
        else
            r.log << QStringLiteral("未注入代理环境变量");
        return r;
    }

private:
    QString m_cli;
    QString m_manual;
    QString m_description = QStringLiteral("尚未检测");
};

} // namespace

PlatformLauncher *createLinuxLauncher()
{
    return new LinuxLauncher;
}

#endif // Q_OS_LINUX