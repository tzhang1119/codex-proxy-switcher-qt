#include "cli.h"

#include <QCoreApplication>
#include <QStringConverter>
#include <QTextStream>

#include <cstring>

#include "launcher.h"
#include "settings.h"

#if defined(Q_OS_WIN)
#  include <windows.h>
#  include <cstdio>
#endif

namespace {

const char *kVersion = "0.0.1";

// 退出码：0 成功 / 1 启动失败 / 2 参数或目标问题
enum ExitCode { kOk = 0, kLaunchFailed = 1, kUsageOrTarget = 2 };

QTextStream &out()
{
    static QTextStream stream(stdout);
    static bool configured = false;
    if (!configured) {
        stream.setEncoding(QStringConverter::Utf8);
        configured = true;
    }
    return stream;
}

// GUI 子系统程序默认没有控制台，从 cmd/PowerShell 启动时把父进程控制台接回来
void attachParentConsole()
{
#if defined(Q_OS_WIN)
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        // 只有在没有可用标准输出时才接管控制台，否则会破坏 `exe > file` / 管道
        const HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
        if (h == nullptr || h == INVALID_HANDLE_VALUE) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
        SetConsoleOutputCP(CP_UTF8);
    }
#endif
}

void printHelp()
{
    QTextStream &o = out();
    o << "Codex Proxy Switcher " << kVersion << "\n\n";
    o << "用法：\n";
    o << "  CodexProxySwitcher                     打开图形界面\n";
    o << "  CodexProxySwitcher --launch proxy      用当前预设以代理模式启动 Codex\n";
    o << "  CodexProxySwitcher --launch native     以原生模式启动 Codex\n\n";
    o << "选项：\n";
    o << "  --preset <名称>   指定预设（默认用界面上选中的那个）\n";
    o << "  --port <端口>     临时覆盖端口，不写入配置\n";
    o << "  --host <地址>     临时覆盖代理地址\n";
    o << "  --path <路径>     临时指定 Codex 可执行文件或安装目录，优先于配置里的值\n";
    o << "  --list            列出全部预设\n";
    o << "  --detect          只探测 Codex 位置，不启动\n";
    o << "  --minimized       图形界面启动时直接驻留托盘\n";
    o << "  --help, -h        显示本帮助\n";
    o << "  --version, -v     显示版本号\n\n";
    o << "退出码：0 成功 / 1 启动失败 / 2 参数或目标问题\n";
    o.flush();
}

void printVersion()
{
    out() << "Codex Proxy Switcher " << kVersion << "\n";
    out().flush();
}

int findPresetByName(const AppSettings &s, const QString &name)
{
    for (int i = 0; i < s.presets.size(); ++i) {
        if (s.presets.at(i).name.compare(name, Qt::CaseInsensitive) == 0)
            return i;
    }
    for (int i = 0; i < s.presets.size(); ++i) {
        if (s.presets.at(i).name.contains(name, Qt::CaseInsensitive))
            return i;
    }
    return -1;
}

int listPresets()
{
    const AppSettings s = AppSettings::load();
    QTextStream &o = out();
    o << "预设列表（共 " << s.presets.size() << " 个，* 为当前选中）：\n";
    for (int i = 0; i < s.presets.size(); ++i) {
        const ProxyPreset &p = s.presets.at(i);
        o << (i == s.activePreset ? "  * " : "    ") << p.name << "  " << p.url()
          << "  NO_PROXY=" << p.noProxy << "\n";
    }
    if (!s.manualCodexPath.isEmpty())
        o << "\n手动指定路径：" << s.manualCodexPath << "\n";
    o.flush();
    return kOk;
}

int detectTarget(const QString &manualOverride)
{
    const AppSettings s = AppSettings::load();
    PlatformLauncher *launcher = createPlatformLauncher();
    launcher->setManualTarget(manualOverride.isEmpty() ? s.manualCodexPath : manualOverride);

    const bool ok = launcher->refreshTarget();
    QTextStream &o = out();
    o << "平台：" << launcher->platformName() << "\n";
    o << "目标：" << launcher->targetDescription() << "\n";
    o << "状态：" << (ok ? "可用" : "不可用") << "\n";
    o.flush();

    delete launcher;
    return ok ? kOk : kUsageOrTarget;
}

int launchTarget(LaunchMode mode, const QString &presetName, bool hasPort, int port,
                 bool hasHost, const QString &host, const QString &manualOverride)
{
    const AppSettings s = AppSettings::load();

    ProxyConfig cfg = s.active().toConfig();
    QString presetLabel = s.active().name;

    if (!presetName.isEmpty()) {
        const int index = findPresetByName(s, presetName);
        if (index < 0) {
            out() << "找不到预设：" << presetName << "\n";
            out() << "用 --list 查看现有预设。\n";
            out().flush();
            return kUsageOrTarget;
        }
        cfg = s.presets.at(index).toConfig();
        presetLabel = s.presets.at(index).name;
    }

    if (hasPort)
        cfg.port = port;
    if (hasHost)
        cfg.host = host;

    if (mode == LaunchMode::Proxy && (cfg.port < 1 || cfg.port > 65535)) {
        out() << "代理端口无效：" << cfg.port << "\n";
        out().flush();
        return kUsageOrTarget;
    }

    PlatformLauncher *launcher = createPlatformLauncher();
    launcher->setManualTarget(manualOverride.isEmpty() ? s.manualCodexPath : manualOverride);

    QTextStream &o = out();
    if (!launcher->refreshTarget()) {
        o << "未检测到 Codex：" << launcher->targetDescription() << "\n";
        o << "可在图形界面里手动指定安装路径，或先用 --detect 排查。\n";
        o.flush();
        delete launcher;
        return kUsageOrTarget;
    }

    o << "目标：" << launcher->targetDescription() << "\n";
    if (mode == LaunchMode::Proxy)
        o << "预设：" << presetLabel << "（" << cfg.url() << "）\n";
    else
        o << "模式：原生（不注入代理）\n";
    o.flush();

    const LaunchResult result = launcher->launch(mode, cfg);
    for (const QString &line : result.log)
        o << "  " << line << "\n";
    o << (result.ok ? "成功：" : "失败：") << result.message << "\n";
    o.flush();

    delete launcher;
    return result.ok ? kOk : kLaunchFailed;
}

} // namespace

bool Cli::looksLikeCli(int argc, char **argv)
{
    // 除 --minimized（自启时用，属于 GUI 参数）和 macOS Finder 附带的 -psn_xxx 之外，
    // 只要带了任何参数就交给命令行分支处理：
    // 这样 `--nope` 会报“未知参数”并返回退出码 2，而不是静默弹出图形界面。
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (arg == nullptr || *arg == '\0')
            continue;
        if (std::strcmp(arg, "--minimized") == 0)
            continue;
        if (std::strncmp(arg, "-psn", 4) == 0)
            continue;
        return true;
    }
    return false;
}

int Cli::run(const QStringList &arguments)
{
    attachParentConsole();

    // arguments[0] 是可执行文件路径
    enum Command { CmdNone, CmdHelp, CmdVersion, CmdList, CmdDetect, CmdLaunch };

    LaunchMode mode = LaunchMode::Proxy;
    QString presetName;
    bool hasPort = false;
    int port = 0;
    bool hasHost = false;
    QString host;
    QString manualOverride;

    // 先扫完全部参数再执行，否则 `--detect --path X` 这类「选项写在命令后面」
    // 的写法会因为提前 return 而拿不到后面的取值。
    Command command = CmdNone;

    for (int i = 1; i < arguments.size(); ++i) {
        const QString &arg = arguments.at(i);

        auto nextValue = [&](const QString &flag) -> QString {
            if (i + 1 >= arguments.size()) {
                out() << "参数 " << flag << " 缺少取值。\n";
                out().flush();
                return {};
            }
            return arguments.at(++i);
        };

        if (arg == QLatin1String("--help") || arg == QLatin1String("-h")) {
            command = CmdHelp;
            continue;
        }
        if (arg == QLatin1String("--version") || arg == QLatin1String("-v")) {
            command = CmdVersion;
            continue;
        }
        if (arg == QLatin1String("--list") || arg == QLatin1String("--list-presets")) {
            command = CmdList;
            continue;
        }
        if (arg == QLatin1String("--detect")) {
            if (command != CmdLaunch)
                command = CmdDetect;
            continue;
        }
        if (arg == QLatin1String("--launch")) {
            const QString value = nextValue(arg).trimmed().toLower();
            if (value.isEmpty())
                return kUsageOrTarget;
            if (value == QLatin1String("proxy")) {
                mode = LaunchMode::Proxy;
            } else if (value == QLatin1String("native")) {
                mode = LaunchMode::Native;
            } else {
                out() << "未知的启动模式：" << value << "（应为 proxy 或 native）\n";
                out().flush();
                return kUsageOrTarget;
            }
            command = CmdLaunch;
            continue;
        }
        if (arg == QLatin1String("--preset")) {
            presetName = nextValue(arg);
            if (presetName.isEmpty())
                return kUsageOrTarget;
            continue;
        }
        if (arg == QLatin1String("--port")) {
            bool ok = false;
            const int value = nextValue(arg).toInt(&ok);
            if (!ok || value < 1 || value > 65535) {
                out() << "--port 需要 1-65535 之间的整数。\n";
                out().flush();
                return kUsageOrTarget;
            }
            hasPort = true;
            port = value;
            continue;
        }
        if (arg == QLatin1String("--host")) {
            host = nextValue(arg).trimmed();
            if (host.isEmpty())
                return kUsageOrTarget;
            hasHost = true;
            continue;
        }
        if (arg == QLatin1String("--path")) {
            manualOverride = nextValue(arg);
            if (manualOverride.isEmpty())
                return kUsageOrTarget;
            continue;
        }
        if (arg == QLatin1String("--minimized")) {
            continue;  // 仅对 GUI 模式有意义，命令行模式下忽略
        }

        out() << "未知参数：" << arg << "\n\n";
        printHelp();
        return kUsageOrTarget;
    }

    switch (command) {
    case CmdHelp:
        printHelp();
        return kOk;
    case CmdVersion:
        printVersion();
        return kOk;
    case CmdList:
        return listPresets();
    case CmdDetect:
        return detectTarget(manualOverride);
    case CmdLaunch:
        return launchTarget(mode, presetName, hasPort, port, hasHost, host, manualOverride);
    case CmdNone:
        break;
    }

    // 没有 --launch 但带了其他选项：打印帮助，避免静默做错事
    printHelp();
    return kUsageOrTarget;
}