#include <QtGlobal>

// 该文件只在 Windows 下参与编译，其余平台编译成空单元
#if defined(Q_OS_WIN)

#include "launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QProcess>
#include <QStringList>
#include <QThread>
#include <QVector>
#include <QXmlStreamReader>

#include <cwchar>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>

namespace {

// ---------------------------------------------------------------------------
// 用户级环境变量（HKCU\Environment）读写与备份
// ---------------------------------------------------------------------------

struct EnvBackup
{
    QString name;
    bool    existed = false;
    QString value;
};

bool regReadEnv(const QString &name, QString *out)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;

    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key, reinterpret_cast<LPCWSTR>(name.utf16()), nullptr,
                               &type, nullptr, &size);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
        RegCloseKey(key);
        return false;
    }

    QByteArray buf(static_cast<int>(size) + 2, '\0');
    rc = RegQueryValueExW(key, reinterpret_cast<LPCWSTR>(name.utf16()), nullptr,
                          &type, reinterpret_cast<LPBYTE>(buf.data()), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS)
        return false;

    *out = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(buf.constData()));
    return true;
}

bool regWriteEnv(const QString &name, const QString &value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Environment", 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    const std::wstring w = value.toStdWString();
    const DWORD bytes = static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t));
    const LONG rc = RegSetValueExW(key, reinterpret_cast<LPCWSTR>(name.utf16()), 0, REG_SZ,
                                   reinterpret_cast<const BYTE *>(w.c_str()), bytes);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool regDeleteEnv(const QString &name)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;
    const LONG rc = RegDeleteValueW(key, reinterpret_cast<LPCWSTR>(name.utf16()));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
}

// 让资源管理器等进程刷新环境块，新建进程才会继承到新变量
void broadcastEnvChanged()
{
    DWORD_PTR result = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                        reinterpret_cast<LPARAM>(L"Environment"),
                        SMTO_ABORTIFHUNG, 2000, &result);
}

// ---------------------------------------------------------------------------
// MSIX 应用激活
// ---------------------------------------------------------------------------

// 显式声明 GUID，避开 __uuidof 在不同编译器上的差异
const GUID kClsidApplicationActivationManager =
    {0x45BA127D, 0x10A8, 0x46EA, {0x8A, 0xB7, 0x56, 0xEA, 0x90, 0x78, 0x94, 0x3C}};
const GUID kIidApplicationActivationManager =
    {0x2E941141, 0x7F97, 0x4756, {0xBA, 0x1D, 0x9D, 0xEC, 0xDE, 0x89, 0x4A, 0x3D}};

QString hresultText(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(static_cast<quint32>(hr), 8, 16, QChar('0'));
}

HRESULT activateByAumid(const QString &aumid, DWORD *processId)
{
    // 工作线程需要自行初始化 COM
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(init);

    IApplicationActivationManager *manager = nullptr;
    HRESULT hr = CoCreateInstance(kClsidApplicationActivationManager, nullptr,
                                  CLSCTX_LOCAL_SERVER,
                                  kIidApplicationActivationManager,
                                  reinterpret_cast<void **>(&manager));
    if (SUCCEEDED(hr) && manager) {
        hr = manager->ActivateApplication(
            reinterpret_cast<LPCWSTR>(aumid.utf16()), nullptr, AO_NONE, processId);
        manager->Release();
    }

    if (needUninit)
        CoUninitialize();
    return hr;
}

// ---------------------------------------------------------------------------
// 安装位置探测
// ---------------------------------------------------------------------------

struct TargetInfo
{
    QString installLocation;
    QString familyName;
    QString appId;
    QString exePath;

    bool hasAumid() const { return !familyName.isEmpty() && !appId.isEmpty(); }
    QString aumid() const { return familyName + QLatin1Char('!') + appId; }
};

QString readApplicationId(const QString &installLocation)
{
    QFile f(installLocation + QStringLiteral("/AppxManifest.xml"));
    if (!f.open(QIODevice::ReadOnly))
        return {};

    QXmlStreamReader xml(&f);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name().toString() == QLatin1String("Application")) {
            const QString id = xml.attributes().value(QStringLiteral("Id")).toString();
            if (!id.isEmpty())
                return id;
        }
    }
    return {};
}

QString appxManifestExecutable(const QString &installLocation)
{
    QFile f(installLocation + QStringLiteral("/AppxManifest.xml"));
    if (!f.open(QIODevice::ReadOnly))
        return {};

    QXmlStreamReader xml(&f);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name().toString() == QLatin1String("Application")) {
            const QString exe = xml.attributes().value(QStringLiteral("Executable")).toString();
            if (!exe.isEmpty())
                return QDir(installLocation).absoluteFilePath(exe);
        }
    }
    return {};
}

// 不依赖 PATH：某些环境（精简系统、从受限 shell 继承的进程）里 System32 不在 PATH 上
QString powershellPath()
{
    const QString sysRoot = qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"));
    const QString full = sysRoot + QStringLiteral("/System32/WindowsPowerShell/v1.0/powershell.exe");
    if (QFileInfo::exists(full))
        return full;
    return QStringLiteral("powershell.exe");
}

bool queryPackageByPowerShell(TargetInfo *info)
{
    QProcess p;
    p.setProgram(powershellPath());
    p.setArguments({
        QStringLiteral("-NoProfile"),
        QStringLiteral("-NonInteractive"),
        QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
        QStringLiteral("-Command"),
        // 关键：PrimaryRuntime 之类的依赖包 IsFramework=True，没有 <Application> 入口，
        // 拿它去激活只会得到 0x80270254。这里必须过滤掉，只留真正带入口应用的主包。
        QStringLiteral("$p = Get-AppxPackage -Name 'OpenAI.Codex*' | "
                       "Where-Object { -not $_.IsFramework -and -not $_.IsResource } | "
                       "Where-Object { (Test-Path (Join-Path $_.InstallLocation 'AppxManifest.xml')) } | "
                       "Where-Object { (Get-Content (Join-Path $_.InstallLocation 'AppxManifest.xml') -Raw) -match '<Application ' } | "
                       "Select-Object -First 1; "
                       "if ($p) { Write-Output ($p.InstallLocation + '|' + $p.PackageFamilyName) }")
    });
    p.start();
    if (!p.waitForFinished(10000)) {
        p.kill();
        p.waitForFinished(1000);
        return false;
    }

    const QString out = QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
    if (out.isEmpty())
        return false;

    const QStringList parts = out.split(QLatin1Char('|'), Qt::SkipEmptyParts);
    if (parts.size() < 2)
        return false;

    info->installLocation = parts.at(0).trimmed();
    info->familyName = parts.at(1).trimmed();
    if (info->installLocation.isEmpty() || info->familyName.isEmpty())
        return false;

    info->appId = readApplicationId(info->installLocation);
    if (info->appId.isEmpty())
        return false;  // 没有 Application 入口 = 不是可激活的主包（如 Runtime 依赖包）
    info->exePath = appxManifestExecutable(info->installLocation);
    return true;
}

// PowerShell 不可用或 Get-AppxPackage 被策略限制时的兜底：扫 WindowsApps 目录名
bool scanWindowsAppsFolder(TargetInfo *info)
{
    const QStringList roots = {
        QStringLiteral("C:/Program Files/WindowsApps"),
        QStringLiteral("D:/Program Files/WindowsApps")
    };

    for (const QString &root : roots) {
        QDir dir(root);
        if (!dir.exists())
            continue;

        const QStringList entries = dir.entryList({QStringLiteral("OpenAI.Codex*")},
                                                  QDir::Dirs | QDir::Hidden | QDir::System);
        for (const QString &name : entries) {
            // 目录名形如 OpenAI.Codex_1.2.3.0_x64__2p2nqsd0c76g0
            const QStringList seg = name.split(QLatin1Char('_'));
            if (seg.size() < 6)
                continue;

            const QString location = dir.absoluteFilePath(name);
            const QString appId = readApplicationId(location);
            if (appId.isEmpty())
                continue;  // 依赖包/资源包没有应用入口，跳过

            info->installLocation = location;
            info->familyName = seg.at(0) + QLatin1Char('_') + seg.at(5);
            info->appId = appId;
            info->exePath = appxManifestExecutable(location);
            return true;
        }
    }
    return false;
}

// explorer 拉起 shell:AppsFolder\<aumid> 时，进程创建成功不代表应用真的起来了
// （AUMID 无效时 explorer 也会立刻成功返回，什么都不做）。用一个轻量的进程快照判断。
bool anyCodexProcessRunning()
{
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);

    bool found = false;
    if (Process32FirstW(snap, &entry)) {
        do {
            const QString name = QString::fromWCharArray(entry.szExeFile);
            if (name.contains(QStringLiteral("codex"), Qt::CaseInsensitive)) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &entry));
    }

    CloseHandle(snap);
    return found;
}

QString findLooseExecutable()
{
    const QStringList candidates = {
        qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Programs/Codex/Codex.exe"),
        qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Programs/codex/Codex.exe"),
        qEnvironmentVariable("ProgramFiles") + QStringLiteral("/Codex/Codex.exe"),
        qEnvironmentVariable("ProgramFiles(x86)") + QStringLiteral("/Codex/Codex.exe")
    };
    for (const QString &c : candidates) {
        if (!c.isEmpty() && QFileInfo::exists(c))
            return QDir::toNativeSeparators(c);
    }
    return {};
}

QString ensureNative(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

// 手动指定路径的解析：既接受 exe，也接受安装目录
QString resolveManualExe(const QString &path)
{
    const QFileInfo fi(path);
    if (fi.isFile())
        return QDir::toNativeSeparators(fi.absoluteFilePath());

    if (fi.isDir()) {
        const QDir dir(fi.absoluteFilePath());
        const QStringList direct = {
            dir.absoluteFilePath(QStringLiteral("Codex.exe")),
            dir.absoluteFilePath(QStringLiteral("codex.exe")),
            dir.absoluteFilePath(QStringLiteral("app/Codex.exe"))
        };
        for (const QString &c : direct) {
            if (QFileInfo::exists(c))
                return QDir::toNativeSeparators(c);
        }

        // 兜底：目录里找名字含 codex 的 exe
        const QFileInfoList found = dir.entryInfoList({QStringLiteral("*.exe")}, QDir::Files, QDir::Name);
        for (const QFileInfo &e : found) {
            if (e.completeBaseName().contains(QStringLiteral("codex"), Qt::CaseInsensitive))
                return QDir::toNativeSeparators(e.absoluteFilePath());
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// 直接创建进程并注入自定义环境块（不走 MSIX，用于非商店版安装）
// ---------------------------------------------------------------------------

std::wstring buildEnvironmentBlock(const QList<QPair<QString, QString>> &overrides)
{
    QStringList entries;

    if (LPWCH block = GetEnvironmentStringsW()) {
        for (LPWCH p = block; *p; p += wcslen(p) + 1) {
            const QString item = QString::fromWCharArray(p);
            if (item.isEmpty() || item.startsWith(QLatin1Char('=')))
                continue;  // 跳过 =C:= 之类的隐藏变量

            const int eq = item.indexOf(QLatin1Char('='));
            const QString name = (eq > 0) ? item.left(eq) : item;

            bool overridden = false;
            for (const auto &o : overrides) {
                if (name.compare(o.first, Qt::CaseInsensitive) == 0) {
                    overridden = true;
                    break;
                }
            }
            if (!overridden)
                entries << item;
        }
        FreeEnvironmentStringsW(block);
    }

    for (const auto &o : overrides)
        entries << o.first + QLatin1Char('=') + o.second;

    QString joined;
    for (const QString &e : entries) {
        joined += e;
        joined += QChar('\0');
    }
    joined += QChar('\0');

    return std::wstring(reinterpret_cast<const wchar_t *>(joined.utf16()),
                        static_cast<size_t>(joined.size()));
}

bool spawnWithEnvironment(const QString &exePath,
                          const QList<QPair<QString, QString>> &overrides,
                          QString *errorOut)
{
    std::wstring env = buildEnvironmentBlock(overrides);
    const std::wstring exe = exePath.toStdWString();
    const std::wstring work = QFileInfo(exePath).absolutePath().toStdWString();
    std::wstring cmd = QStringLiteral("\"%1\"").arg(exePath).toStdWString();

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                                   CREATE_UNICODE_ENVIRONMENT, env.data(),
                                   work.c_str(), &si, &pi);
    if (!ok) {
        if (errorOut)
            *errorOut = QStringLiteral("CreateProcess 失败，错误码 %1").arg(GetLastError());
        return false;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

// ---------------------------------------------------------------------------
// 后端实现
// ---------------------------------------------------------------------------

class WindowsLauncher : public PlatformLauncher
{
public:
    QString platformName() const override { return QStringLiteral("Windows"); }

    bool refreshTarget() override
    {
        // 手动指定优先：走 CreateProcessW + 自定义环境块，不碰注册表
        if (!m_manual.isEmpty()) {
            const QString exe = resolveManualExe(m_manual);
            if (!exe.isEmpty()) {
                m_info = TargetInfo();
                m_info.exePath = exe;
                m_description = QStringLiteral("%1（手动指定）").arg(exe);
                m_available = true;
                return true;
            }
            m_info = TargetInfo();
            m_description = QStringLiteral("手动指定的路径无效：%1").arg(m_manual);
            m_available = false;
            return false;
        }

        TargetInfo info;
        const bool viaAppx = queryPackageByPowerShell(&info) || scanWindowsAppsFolder(&info);

        if (viaAppx) {
            m_info = info;
            m_description = QStringLiteral("%1（MSIX 商店应用）").arg(info.aumid());
            m_available = true;
            return true;
        }

        const QString loose = findLooseExecutable();
        if (!loose.isEmpty()) {
            m_info = TargetInfo();
            m_info.exePath = loose;
            m_description = QStringLiteral("%1（独立安装）").arg(ensureNative(loose));
            m_available = true;
            return true;
        }

        m_info = TargetInfo();
        m_description = QStringLiteral("未检测到 Codex 桌面端，请先安装");
        m_available = false;
        return false;
    }

    QString targetDescription() const override { return m_description; }
    bool targetAvailable() const override { return m_available; }

    void setManualTarget(const QString &path) override { m_manual = path.trimmed(); }
    QString manualTarget() const override { return m_manual; }

    LaunchResult launch(LaunchMode mode, const ProxyConfig &cfg) override
    {
        LaunchResult r;

        if (!m_available)
            refreshTarget();
        if (!m_available) {
            r.message = QStringLiteral("未检测到 Codex 桌面端，无法启动");
            return r;
        }

        const bool useProxy = (mode == LaunchMode::Proxy);
        if (useProxy && (cfg.port < 1 || cfg.port > 65535)) {
            r.message = QStringLiteral("代理端口无效：%1").arg(cfg.port);
            return r;
        }

        const QList<QPair<QString, QString>> overrides = {
            {QStringLiteral("HTTP_PROXY"),  cfg.url()},
            {QStringLiteral("HTTPS_PROXY"), cfg.url()},
            {QStringLiteral("ALL_PROXY"),   cfg.url()},
            {QStringLiteral("NO_PROXY"),    cfg.noProxy}
        };

        // 非商店版：直接带环境块创建进程，无需改注册表
        if (!m_info.hasAumid() && !m_info.exePath.isEmpty()) {
            QString err;
            if (!spawnWithEnvironment(m_info.exePath, useProxy ? overrides : QList<QPair<QString, QString>>(), &err)) {
                r.message = QStringLiteral("启动失败：%1").arg(err);
                return r;
            }
            r.ok = true;
            r.message = useProxy ? QStringLiteral("已以代理模式启动 Codex（独立安装版）")
                                 : QStringLiteral("已以原生模式启动 Codex（独立安装版）");
            r.log << (useProxy ? QStringLiteral("已注入 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY = %1").arg(cfg.url())
                               : QStringLiteral("未注入代理环境变量"));
            return r;
        }

        // 商店版：只有激活前临时改用户级环境变量这一条路
        QVector<EnvBackup> backups;
        auto applyEnv = [&]() {
            for (const auto &o : overrides) {
                EnvBackup b;
                b.name = o.first;
                b.existed = regReadEnv(o.first, &b.value);
                backups.append(b);
                if (!regWriteEnv(o.first, o.second))
                    r.log << QStringLiteral("写入环境变量 %1 失败").arg(o.first);
            }
            broadcastEnvChanged();
        };
        auto restoreEnv = [&]() {
            for (const EnvBackup &b : backups) {
                if (b.existed)
                    regWriteEnv(b.name, b.value);
                else
                    regDeleteEnv(b.name);
            }
            if (!backups.isEmpty()) {
                broadcastEnvChanged();
                r.log << QStringLiteral("已恢复原有环境变量");
            }
            backups.clear();
        };

        DWORD pid = 0;
        HRESULT hr = E_FAIL;

        if (useProxy) {
            applyEnv();
            // 给广播和激活链路一点时间拿到新的环境块
            QThread::msleep(500);
            r.log << QStringLiteral("已临时注入 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY = %1").arg(cfg.url());
        }

        hr = activateByAumid(m_info.aumid(), &pid);

        if (SUCCEEDED(hr)) {
            r.ok = true;
            r.message = useProxy ? QStringLiteral("已以代理模式启动 Codex")
                                 : QStringLiteral("已以原生模式启动 Codex");
            r.log << QStringLiteral("AppUserModelID：%1").arg(m_info.aumid());
            r.log << QStringLiteral("进程已激活，PID %1").arg(pid);
        } else {
            r.log << QStringLiteral("MSIX 激活失败：%1，尝试 explorer 兜底").arg(hresultText(hr));

            // explorer 已在广播后刷新过环境块，由它拉起即可继承代理变量
            const QString args = QStringLiteral("shell:AppsFolder\\") + m_info.aumid();
            QProcess::startDetached(QStringLiteral("explorer.exe"), QStringList{args});

            // explorer 总会“启动成功”，只能靠进程是否存在来判断真实结果
            QThread::msleep(2000);
            if (anyCodexProcessRunning()) {
                r.ok = true;
                r.message = QStringLiteral("已通过 explorer 兜底启动 Codex");
            } else {
                r.ok = false;
                r.message = QStringLiteral("启动失败：激活返回 %1，explorer 兜底也未拉起进程。"
                                           "若 Codex 装在自定义位置，请用“手动指定”选择 Codex.exe。")
                                .arg(hresultText(hr));
            }
        }

        if (useProxy) {
            // 等目标进程真正读到环境变量再恢复，否则会白注入
            QThread::msleep(r.ok ? 1500 : 300);
            restoreEnv();
        }

        return r;
    }

private:
    TargetInfo m_info;
    QString    m_description = QStringLiteral("尚未检测");
    QString    m_manual;
    bool       m_available = false;
};

} // namespace

PlatformLauncher *createWindowsLauncher()
{
    return new WindowsLauncher;
}

#endif // Q_OS_WIN