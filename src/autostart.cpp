#include "autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QString>

#include <string>

#if defined(Q_OS_MACOS)
#  include <unistd.h>
#endif

#if defined(Q_OS_WIN)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace {

// 统一的启动命令：程序本身 + --minimized
QString launchCommand()
{
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    return QStringLiteral("\"%1\" --minimized").arg(exe);
}

} // namespace

#if defined(Q_OS_WIN)

namespace {

const wchar_t *kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t *kValueName = L"CodexProxySwitcher";

} // namespace

bool AutoStart::isSupported() { return true; }

bool AutoStart::isEnabled()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;

    wchar_t buffer[2048] = {0};
    DWORD size = static_cast<DWORD>(sizeof(buffer));
    const LONG rc = RegQueryValueExW(key, kValueName, nullptr, nullptr,
                                     reinterpret_cast<LPBYTE>(buffer), &size);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool AutoStart::setEnabled(bool enabled, QString *errorMessage)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                        KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法打开注册表 Run 键");
        return false;
    }

    bool ok = false;
    if (enabled) {
        const std::wstring cmd = launchCommand().toStdWString();
        const DWORD bytes = static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t));
        ok = RegSetValueExW(key, kValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE *>(cmd.c_str()), bytes) == ERROR_SUCCESS;
        if (!ok && errorMessage)
            *errorMessage = QStringLiteral("写入 Run 键失败，错误码 %1").arg(GetLastError());
    } else {
        const LONG rc = RegDeleteValueW(key, kValueName);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
        if (!ok && errorMessage)
            *errorMessage = QStringLiteral("删除 Run 键失败，错误码 %1").arg(rc);
    }

    RegCloseKey(key);
    return ok;
}

QString AutoStart::description()
{
    return QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\CodexProxySwitcher");
}

#elif defined(Q_OS_MACOS)

namespace {

QString plistPath()
{
    return QDir::homePath() +
           QStringLiteral("/Library/LaunchAgents/io.github.codexproxyswitcher.plist");
}

const QString kLabel = QStringLiteral("io.github.codexproxyswitcher");

} // namespace

bool AutoStart::isSupported() { return true; }

bool AutoStart::isEnabled()
{
    return QFileInfo::exists(plistPath());
}

bool AutoStart::setEnabled(bool enabled, QString *errorMessage)
{
    const QString path = plistPath();

    if (!enabled) {
        // 先尝试卸载，再删文件；卸载失败不影响下一次登录不启动
        QProcess::execute(QStringLiteral("/bin/launchctl"),
                          {QStringLiteral("bootout"),
                           QStringLiteral("gui/%1/%2").arg(QString::number(::getuid()), kLabel)});
        if (QFile::exists(path) && !QFile::remove(path)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("无法删除 %1").arg(path);
            return false;
        }
        return true;
    }

    const QString exe = QCoreApplication::applicationFilePath();
    const QString plist = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "    <key>Label</key>\n"
        "    <string>%1</string>\n"
        "    <key>ProgramArguments</key>\n"
        "    <array>\n"
        "        <string>%2</string>\n"
        "        <string>--minimized</string>\n"
        "    </array>\n"
        "    <key>RunAtLoad</key>\n"
        "    <true/>\n"
        "    <key>ProcessType</key>\n"
        "    <string>Interactive</string>\n"
        "</dict>\n"
        "</plist>\n")
        .arg(kLabel, exe.toHtmlEscaped());

    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法写入 %1").arg(path);
        return false;
    }
    f.write(plist.toUtf8());
    f.close();

    // 立即生效（失败也无妨，下次登录仍会启动）
    QProcess::execute(QStringLiteral("/bin/launchctl"),
                      {QStringLiteral("bootstrap"),
                       QStringLiteral("gui/%1").arg(QString::number(::getuid())), path});
    return true;
}

QString AutoStart::description()
{
    return plistPath();
}

#elif defined(Q_OS_LINUX)

namespace {

QString desktopFilePath()
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return config + QStringLiteral("/autostart/codex-proxy-switcher.desktop");
}

} // namespace

bool AutoStart::isSupported() { return true; }

bool AutoStart::isEnabled()
{
    return QFileInfo::exists(desktopFilePath());
}

bool AutoStart::setEnabled(bool enabled, QString *errorMessage)
{
    const QString path = desktopFilePath();

    if (!enabled) {
        if (QFile::exists(path) && !QFile::remove(path)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("无法删除 %1").arg(path);
            return false;
        }
        return true;
    }

    const QString entry = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Codex Proxy Switcher\n"
        "Comment=登录后驻留托盘\n"
        "Exec=%1\n"
        "Terminal=false\n"
        "X-GNOME-Autostart-enabled=true\n")
        .arg(launchCommand());

    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法写入 %1").arg(path);
        return false;
    }
    f.write(entry.toUtf8());
    f.close();
    return true;
}

QString AutoStart::description()
{
    return desktopFilePath();
}

#else

bool AutoStart::isSupported() { return false; }
bool AutoStart::isEnabled() { return false; }

bool AutoStart::setEnabled(bool, QString *errorMessage)
{
    if (errorMessage)
        *errorMessage = QStringLiteral("当前平台不支持开机自启动");
    return false;
}

QString AutoStart::description() { return {}; }

#endif