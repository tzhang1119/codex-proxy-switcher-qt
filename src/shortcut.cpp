#include "shortcut.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace {

QString appExecutable()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

#if defined(Q_OS_WIN)
QString psQuote(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('\''), QStringLiteral("''"));
    return out;
}
#endif

} // namespace

QString desktopShortcutTarget()
{
    const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
#if defined(Q_OS_WIN)
    return desktop + QStringLiteral("/Codex Proxy Switcher.lnk");
#elif defined(Q_OS_MACOS)
    return desktop + QStringLiteral("/Codex Proxy Switcher");
#else
    return desktop + QStringLiteral("/codex-proxy-switcher.desktop");
#endif
}

bool createDesktopShortcut(QString *errorMessage)
{
    const QString link = desktopShortcutTarget();

#if defined(Q_OS_WIN)
    const QString exe = appExecutable();
    const QString script = QStringLiteral(
        "$ws = New-Object -ComObject WScript.Shell; "
        "$sc = $ws.CreateShortcut('%1'); "
        "$sc.TargetPath = '%2'; "
        "$sc.WorkingDirectory = '%3'; "
        "$sc.IconLocation = '%2,0'; "
        "$sc.Description = 'Codex Proxy Switcher'; "
        "$sc.Save()")
        .arg(psQuote(link), psQuote(exe), psQuote(QFileInfo(exe).absolutePath()));

    QProcess p;
    // 用绝对路径：精简系统或从受限 shell 继承的进程里，PATH 可能不含 System32
    QString powershell = qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"))
                         + QStringLiteral("/System32/WindowsPowerShell/v1.0/powershell.exe");
    if (!QFileInfo::exists(powershell))
        powershell = QStringLiteral("powershell.exe");

    p.start(powershell,
            {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"),
             QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
             QStringLiteral("-Command"), script});
    if (!p.waitForFinished(15000)) {
        p.kill();
        if (errorMessage)
            *errorMessage = QStringLiteral("创建快捷方式超时");
        return false;
    }
    p.waitForFinished(500);

    if (QFileInfo::exists(link))
        return true;

    if (errorMessage) {
        *errorMessage = QString::fromLocal8Bit(p.readAllStandardError()).trimmed();
        if (errorMessage->isEmpty())
            *errorMessage = QStringLiteral("未生成 lnk 文件");
    }
    return false;

#elif defined(Q_OS_MACOS)
    // 优先链接 .app 包本身；不在 bundle 内时退化为链接可执行文件
    QString target = QCoreApplication::applicationFilePath();
    QDir dir = QFileInfo(target).absoluteDir();          // .../CodexProxySwitcher.app/Contents/MacOS
    if (dir.dirName() == QStringLiteral("MacOS")) {
        dir.cdUp();                                      // Contents
        if (dir.dirName() == QStringLiteral("Contents")) {
            dir.cdUp();                                  // CodexProxySwitcher.app
            if (dir.dirName().endsWith(QStringLiteral(".app")))
                target = dir.absolutePath();
        }
    }

    QFile::remove(link);
    if (QFile::link(target, link))
        return true;

    if (errorMessage)
        *errorMessage = QStringLiteral("无法创建符号链接：%1").arg(link);
    return false;

#else
    const QString appDir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    QDir().mkpath(appDir);

    const QString desktopEntry = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Codex Proxy Switcher\n"
        "Comment=以原生或代理模式启动 Codex\n"
        "Exec=\"%1\"\n"
        "Icon=network-vpn\n"
        "Terminal=false\n"
        "Categories=Development;Network;\n")
        .arg(appExecutable());

    const QString appFile = appDir + QStringLiteral("/codex-proxy-switcher.desktop");
    for (const QString &path : {appFile, link}) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("无法写入 %1").arg(path);
            return false;
        }
        f.write(desktopEntry.toUtf8());
        f.close();
        QFile::setPermissions(path,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                              QFileDevice::ReadGroup | QFileDevice::ReadOther);
    }

    // GNOME 桌面需要标记为可信才会显示成图标
    QProcess::execute(QStringLiteral("gio"),
                      {QStringLiteral("set"), link,
                       QStringLiteral("metadata::trusted"), QStringLiteral("true")});
    return true;
#endif
}