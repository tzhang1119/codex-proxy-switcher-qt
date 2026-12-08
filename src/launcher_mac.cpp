#include <QtGlobal>

#if defined(Q_OS_MACOS)

#include "launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>

namespace {

QStringList bundleCandidates()
{
    return {
        QStringLiteral("/Applications/Codex.app"),
        QDir::homePath() + QStringLiteral("/Applications/Codex.app")
    };
}

// 从 .app 包里找出真正的可执行文件：优先 Contents/MacOS 下与包同名者
QString bundleExecutable(const QString &bundlePath)
{
    QDir macos(bundlePath + QStringLiteral("/Contents/MacOS"));
    if (!macos.exists())
        return {};

    const QString base = QFileInfo(bundlePath).completeBaseName();
    const QFileInfoList files = macos.entryInfoList(QDir::Files | QDir::Executable, QDir::Name);

    for (const QFileInfo &fi : files) {
        if (fi.completeBaseName().compare(base, Qt::CaseInsensitive) == 0)
            return fi.absoluteFilePath();
    }
    return files.isEmpty() ? QString() : files.first().absoluteFilePath();
}

QString findBundle()
{
    for (const QString &c : bundleCandidates()) {
        if (QFileInfo(c).isDir())
            return c;
    }

    // Spotlight 兜底：按 bundle id 找
    QProcess p;
    p.start(QStringLiteral("mdfind"),
            {QStringLiteral("kMDItemCFBundleIdentifier == \"com.openai.codex\"")});
    if (p.waitForFinished(4000)) {
        const QStringList hits = QString::fromLocal8Bit(p.readAllStandardOutput())
                                     .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &h : hits) {
            const QString path = h.trimmed();
            if (path.endsWith(QStringLiteral(".app")) && QFileInfo(path).isDir())
                return path;
        }
    }
    return {};
}

QStringList envAssignments(const ProxyConfig &cfg)
{
    return {
        QStringLiteral("HTTP_PROXY=") + cfg.url(),
        QStringLiteral("HTTPS_PROXY=") + cfg.url(),
        QStringLiteral("ALL_PROXY=") + cfg.url(),
        QStringLiteral("NO_PROXY=") + cfg.noProxy
    };
}

class MacLauncher : public PlatformLauncher
{
public:
    QString platformName() const override { return QStringLiteral("macOS"); }

    bool refreshTarget() override
    {
        m_bundle.clear();
        m_cli.clear();
        m_exe.clear();

        // 手动指定优先：接受 .app、包含 .app 的目录，或包内可执行文件
        if (!m_manual.isEmpty()) {
            const QFileInfo fi(m_manual);
            QString bundle;

            if (m_manual.endsWith(QStringLiteral(".app")) && fi.isDir()) {
                bundle = fi.absoluteFilePath();
            } else if (fi.isDir()) {
                const QFileInfoList apps = QDir(fi.absoluteFilePath())
                                               .entryInfoList({QStringLiteral("*.app")}, QDir::Dirs, QDir::Name);
                if (!apps.isEmpty())
                    bundle = apps.first().absoluteFilePath();
            }

            if (!bundle.isEmpty()) {
                const QString exe = bundleExecutable(bundle);
                if (!exe.isEmpty()) {
                    m_bundle = bundle;
                    m_exe = exe;
                    m_description = QStringLiteral("%1（手动指定）").arg(exe);
                    return true;
                }
            }

            if (fi.isFile()) {
                m_exe = fi.absoluteFilePath();
                m_description = QStringLiteral("%1（手动指定）").arg(m_exe);
                return true;
            }

            m_description = QStringLiteral("手动指定的路径无效：%1").arg(m_manual);
            return false;
        }

        const QString bundle = findBundle();
        if (!bundle.isEmpty()) {
            const QString exe = bundleExecutable(bundle);
            if (!exe.isEmpty()) {
                m_bundle = bundle;
                m_exe = exe;
                m_description = m_exe;
                return true;
            }
        }

        const QString cli = QStandardPaths::findExecutable(QStringLiteral("codex"));
        if (!cli.isEmpty()) {
            m_cli = cli;
            m_description = QStringLiteral("%1（CLI，将在终端中启动）").arg(cli);
            return true;
        }

        m_description = QStringLiteral("未检测到 Codex.app，也未在 PATH 中找到 codex");
        return false;
    }

    QString targetDescription() const override { return m_description; }
    bool targetAvailable() const override { return !m_exe.isEmpty() || !m_cli.isEmpty(); }

    void setManualTarget(const QString &path) override { m_manual = path.trimmed(); }
    QString manualTarget() const override { return m_manual; }

    LaunchResult launch(LaunchMode mode, const ProxyConfig &cfg) override
    {
        LaunchResult r;

        if (!targetAvailable())
            refreshTarget();
        if (!targetAvailable()) {
            r.message = QStringLiteral("未检测到 Codex，无法启动");
            return r;
        }

        const bool useProxy = (mode == LaunchMode::Proxy);
        if (useProxy && (cfg.port < 1 || cfg.port > 65535)) {
            r.message = QStringLiteral("代理端口无效：%1").arg(cfg.port);
            return r;
        }

        if (!m_exe.isEmpty())
            return launchApp(useProxy, cfg);
        return launchCli(useProxy, cfg);
    }

private:
    // 桌面版：用 env(1) 前缀启动包内可执行文件，环境变量直接作用于 Codex 进程本身
    LaunchResult launchApp(bool useProxy, const ProxyConfig &cfg)
    {
        LaunchResult r;

        QStringList args;
        if (useProxy)
            args << envAssignments(cfg);
        args << m_exe;

        const bool ok = QProcess::startDetached(QStringLiteral("/usr/bin/env"), args,
                                                QFileInfo(m_exe).absolutePath());
        if (ok) {
            r.ok = true;
            r.message = useProxy ? QStringLiteral("已以代理模式启动 Codex")
                                 : QStringLiteral("已以原生模式启动 Codex");
            r.log << QStringLiteral("目标：%1").arg(m_exe);
            if (useProxy)
                r.log << QStringLiteral("已注入 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY = %1").arg(cfg.url());
            else
                r.log << QStringLiteral("未注入代理环境变量");
            return r;
        }

        r.log << QStringLiteral("直接启动包内可执行文件失败，回退到 open -n");

        QStringList openArgs{QStringLiteral("-n"), QStringLiteral("-a"), m_bundle};
        if (QProcess::startDetached(QStringLiteral("/usr/bin/open"), openArgs)) {
            r.ok = true;
            r.message = QStringLiteral("已通过 LaunchServices 启动 Codex");
            r.log << QStringLiteral("注意：open 方式下代理环境变量可能不被继承，"
                                    "若仍显示 Reconnecting，请检查 Codex.app 是否完整");
            return r;
        }

        r.message = QStringLiteral("启动失败，请确认 Codex.app 位于 /Applications");
        return r;
    }

    // CLI：生成一个导出环境变量后 exec codex 的脚本，交给终端执行
    LaunchResult launchCli(bool useProxy, const ProxyConfig &cfg)
    {
        LaunchResult r;

        const QString scriptPath = QDir::temp().absoluteFilePath(
            QStringLiteral("codex-proxy-switcher-launch.sh"));

        QString script = QStringLiteral("#!/bin/sh\n");
        if (useProxy) {
            for (const QString &kv : envAssignments(cfg))
                script += QStringLiteral("export %1\n").arg(kv);
        }
        script += QStringLiteral("exec \"%1\" \"$@\"\n").arg(m_cli);

        QFile f(scriptPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            r.message = QStringLiteral("无法写入临时启动脚本：%1").arg(scriptPath);
            return r;
        }
        f.write(script.toUtf8());
        f.close();
        QFile::setPermissions(scriptPath,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

        const bool ok = QProcess::startDetached(QStringLiteral("/usr/bin/open"),
                                                {QStringLiteral("-a"), QStringLiteral("Terminal"),
                                                 scriptPath});
        if (!ok) {
            r.message = QStringLiteral("无法打开终端运行 codex，请直接在终端执行 codex");
            return r;
        }

        r.ok = true;
        r.message = useProxy ? QStringLiteral("已在终端中以代理模式启动 codex")
                             : QStringLiteral("已在终端中以原生模式启动 codex");
        if (useProxy)
            r.log << QStringLiteral("已注入 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY = %1").arg(cfg.url());
        return r;
    }

    QString m_bundle;
    QString m_exe;
    QString m_cli;
    QString m_manual;
    QString m_description = QStringLiteral("尚未检测");
};

} // namespace

PlatformLauncher *createMacLauncher()
{
    return new MacLauncher;
}

#endif // Q_OS_MACOS