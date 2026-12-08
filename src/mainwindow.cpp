#include "mainwindow.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include "appicon.h"
#include "autostart.h"
#include "shortcut.h"

#if defined(Q_OS_WIN)
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace {

// 「启动目标」下拉框里各项的标识（不用文本比较，避免多语言下错位）
enum TargetItem {
    TargetSystemDefault = 0,  // 系统默认：按常规位置自动探测
    TargetCustomPath    = 1,  // 已手动指定
    TargetPickFile      = 2,  // 打开“选择可执行文件”
    TargetPickDir       = 3   // 打开“选择安装目录”
};

#if defined(Q_OS_WIN)
QString powershellExePath()
{
    const QString p = qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"))
                      + QStringLiteral("/System32/WindowsPowerShell/v1.0/powershell.exe");
    return QFileInfo::exists(p) ? p : QStringLiteral("powershell.exe");
}

// PowerShell 单引号字面量转义
QString psQuote(const QString &s)
{
    QString v = s;
    v.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QLatin1Char('\'') + v + QLatin1Char('\'');
}

QString windowsTerminalSettingsPath()
{
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList candidates{
        local + QStringLiteral("/Packages/Microsoft.WindowsTerminal_8wekyb3d8bbwe/LocalState/settings.json"),
        local + QStringLiteral("/Microsoft/Windows Terminal/settings.json"),
        local + QStringLiteral("/Packages/Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe/LocalState/settings.json")
    };
    for (const QString &p : candidates)
        if (QFileInfo::exists(p))
            return p;
    return {};
}

// Windows Terminal 的 settings.json 是带注释和尾逗号的 JSONC，先清理成合法 JSON
QString stripJsonc(const QString &in)
{
    QString out;
    out.reserve(in.size());
    bool inString = false;
    bool escaped = false;

    for (int i = 0; i < in.size(); ++i) {
        const QChar c = in.at(i);
        const QChar next = (i + 1 < in.size()) ? in.at(i + 1) : QChar();

        if (inString) {
            out.append(c);
            if (escaped)
                escaped = false;
            else if (c == QLatin1Char('\\'))
                escaped = true;
            else if (c == QLatin1Char('"'))
                inString = false;
            continue;
        }

        if (c == QLatin1Char('"')) {
            inString = true;
            out.append(c);
            continue;
        }

        if (c == QLatin1Char('/') && next == QLatin1Char('/')) {
            while (i < in.size() && in.at(i) != QLatin1Char('\n'))
                ++i;
            if (i < in.size())
                out.append(QLatin1Char('\n'));
            continue;
        }

        if (c == QLatin1Char('/') && next == QLatin1Char('*')) {
            i += 2;
            while (i + 1 < in.size() && !(in.at(i) == QLatin1Char('*') && in.at(i + 1) == QLatin1Char('/')))
                ++i;
            ++i;
            continue;
        }

        out.append(c);
    }

    // 去掉尾逗号
    QString cleaned;
    cleaned.reserve(out.size());
    for (int i = 0; i < out.size(); ++i) {
        if (out.at(i) == QLatin1Char(',')) {
            int j = i + 1;
            while (j < out.size() && out.at(j).isSpace())
                ++j;
            if (j < out.size() && (out.at(j) == QLatin1Char('}') || out.at(j) == QLatin1Char(']')))
                continue;
        }
        cleaned.append(out.at(i));
    }
    return cleaned;
}

enum class ShellKind { PowerShell, Cmd };

struct ShellSpec {
    QString exe;
    ShellKind kind = ShellKind::PowerShell;
};

// 从 Windows Terminal 配置里读默认 profile 的 shell；读不到就用 Windows PowerShell
ShellSpec defaultShellSpec()
{
    ShellSpec spec;
    spec.exe = powershellExePath();

    const QString path = windowsTerminalSettingsPath();
    if (path.isEmpty())
        return spec;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return spec;

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(stripJsonc(QString::fromUtf8(file.readAll())).toUtf8(), &err);
    file.close();
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return spec;

    const QJsonObject root = doc.object();
    QString defaultGuid = root.value(QStringLiteral("defaultProfile")).toString();
    if (defaultGuid.isEmpty())
        defaultGuid = QStringLiteral("{61c54bbd-c2c6-5271-96e7-009a87ff44bf}");

    const QJsonArray list = root.value(QStringLiteral("profiles")).toObject()
                                .value(QStringLiteral("list")).toArray();

    QString commandline;
    QString name;
    for (const QJsonValue &v : list) {
        const QJsonObject p = v.toObject();
        if (p.value(QStringLiteral("guid")).toString().compare(defaultGuid, Qt::CaseInsensitive) == 0) {
            commandline = p.value(QStringLiteral("commandline")).toString();
            name = p.value(QStringLiteral("name")).toString();
            break;
        }
    }

    QString exe = commandline;
    // 展开 %SystemRoot% 之类的变量
    static const QRegularExpression varRe(QStringLiteral("%([^%]+)%"));
    QRegularExpressionMatchIterator it = varRe.globalMatch(exe);
    QString expanded = exe;
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        expanded.replace(m.captured(0), qEnvironmentVariable(m.captured(1).toUtf8().constData()));
    }
    exe = expanded.trimmed();

    if (exe.isEmpty()) {
        // 内置 profile 没有 commandline，按 GUID/名字判断
        if (defaultGuid.compare(QStringLiteral("{0caa0dad-35be-5f56-a8ff-afceeeaa6101}"), Qt::CaseInsensitive) == 0)
            exe = QStringLiteral("cmd.exe");
        else if (name.contains(QStringLiteral("PowerShell"), Qt::CaseInsensitive))
            exe = QFileInfo(exe).isAbsolute() ? exe : powershellExePath();
    }

    if (exe.isEmpty())
        return spec;

    const QString base = QFileInfo(exe).completeBaseName().toLower();
    spec.exe = exe;
    spec.kind = base.startsWith(QStringLiteral("cmd")) ? ShellKind::Cmd : ShellKind::PowerShell;
    return spec;
}

// 把代理变量写进一个 ps1，让新终端用 -File 加载。
// 比 -Command 内联稳：不用和命令行转义、分号、$ 符号缠斗。
QString writeTerminalEnvScript(const QList<QPair<QString, QString>> &env,
                               const QString &nativeDir, QString *error)
{
    const QString dirPath = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dirPath);
    const QString filePath = dirPath + QStringLiteral("/terminal-env.ps1");

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("写不了临时脚本：%1").arg(QDir::toNativeSeparators(filePath));
        return {};
    }

    QStringList lines;
    lines << QStringLiteral("# 由 Codex Proxy Switcher 生成：给新终端注入代理环境变量")
          << QStringLiteral("# 每次启动终端都会被覆盖，不必手工修改");
    for (const auto &kv : env)
        lines << QStringLiteral("$env:%1 = %2").arg(kv.first, psQuote(kv.second));
    lines << QStringLiteral("Set-Location -LiteralPath %1").arg(psQuote(nativeDir));

    // Windows PowerShell 5.1 按 ANSI 读无 BOM 文件，写 UTF-8 BOM 才能保住中文
    file.write("\xEF\xBB\xBF", 3);
    file.write(lines.join(QLatin1Char('\n')).toUtf8());
    file.write("\n", 1);
    file.close();

    return filePath;
}

// 真正拉起终端。做法：直接用默认 profile 的 shell 建一个新控制台，
// 由 Windows 托管到 Windows Terminal，代理变量走脚本注入，
// 避免依赖进程环境继承（wt 是单实例，继承不到新变量）。
bool spawnTerminal(const QString &dir, bool elevated,
                   const QList<QPair<QString, QString>> &env, QString *error)
{
    const QString nativeDir = QDir::toNativeSeparators(QDir(dir).absolutePath());
    if (!QFileInfo(nativeDir).isDir()) {
        if (error)
            *error = QStringLiteral("目录不存在：%1").arg(nativeDir);
        return false;
    }

    const ShellSpec spec = defaultShellSpec();
    QString params;

    if (spec.kind == ShellKind::Cmd) {
        if (!env.isEmpty()) {
            QStringList sets;
            for (const auto &kv : env)
                sets << QStringLiteral("set %1=%2").arg(kv.first, kv.second);
            params = QStringLiteral("/k \"%1\"").arg(sets.join(QStringLiteral("& ")));
        }
    } else {
        params = QStringLiteral("-NoLogo -NoExit");
        if (!env.isEmpty()) {
            const QString script = writeTerminalEnvScript(env, nativeDir, error);
            if (script.isEmpty())
                return false;
            params += QStringLiteral(" -ExecutionPolicy Bypass -File \"%1\"")
                          .arg(QDir::toNativeSeparators(script));
        }
    }

    const std::wstring file = spec.exe.toStdWString();
    const std::wstring paramW = params.toStdWString();
    const std::wstring workDir = nativeDir.toStdWString();

    SHELLEXECUTEINFOW sei = {};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = elevated ? L"runas" : L"open";
    sei.lpFile = file.c_str();
    sei.lpParameters = params.isEmpty() ? nullptr : paramW.c_str();
    sei.lpDirectory = workDir.c_str();
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        const DWORD code = GetLastError();
        if (error) {
            if (code == ERROR_CANCELLED)
                *error = QStringLiteral("提权被取消");
            else
                *error = QStringLiteral("启动终端失败（错误 %1）").arg(static_cast<uint>(code));
        }
        return false;
    }
    if (sei.hProcess)
        CloseHandle(sei.hProcess);
    return true;
}
#endif

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QWidget(parent)
    , m_settings(AppSettings::load())
{
    m_launcher = createPlatformLauncher();
    m_launcher->setManualTarget(m_settings.manualCodexPath);

    m_targetWatcher = new QFutureWatcher<bool>(this);
    m_launchWatcher = new QFutureWatcher<LaunchResult>(this);
    connect(m_targetWatcher, &QFutureWatcher<bool>::finished, this, &MainWindow::onTargetFinished);
    connect(m_launchWatcher, &QFutureWatcher<LaunchResult>::finished, this, &MainWindow::onLaunchFinished);

    buildUi();
    applyStyle();
    setupTray();

    setWindowTitle(tr("Codex Proxy Switcher"));
    setWindowIcon(AppIcon::create(256));
    resize(780, 746);
    setMinimumSize(680, 620);

    reloadPresetCombo(m_settings.activePreset);
    rebuildTargetCombo();

#if defined(Q_OS_WIN)
    if (m_termPathEdit) {
        // 配置里为空时默认展示 $HOME，等用户真正选过一次再写进 term-path
        const QString dir = m_settings.termPath.isEmpty() ? QDir::homePath() : m_settings.termPath;
        m_termPathEdit->setText(QDir::toNativeSeparators(dir));
    }
#endif

    // 代理启动是默认主操作
    m_proxyButton->setFocus(Qt::OtherFocusReason);

    appendLog(tr("配置目录：%1").arg(AppSettings::filePath()));
    appendLog(tr("当前预设：%1 → %2").arg(m_settings.active().name, m_settings.active().url()));

    QTimer::singleShot(0, this, &MainWindow::refreshTarget);
    QTimer::singleShot(140, this, &MainWindow::maybeFirstRun);
}

MainWindow::~MainWindow()
{
    delete m_launcher;
}

void MainWindow::setStartMinimized(bool minimized)
{
    m_startMinimized = minimized;
}

// ---------------------------------------------------------------------------
// 界面构建
// ---------------------------------------------------------------------------

void MainWindow::buildUi()
{
    setObjectName(QStringLiteral("Root"));
    setAttribute(Qt::WA_StyledBackground, true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 顶部标题栏
    auto *header = new QFrame(this);
    header->setObjectName(QStringLiteral("Header"));
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 16, 20, 16);
    headerLayout->setSpacing(14);

    auto *logo = new QLabel(header);
    logo->setFixedSize(40, 40);
    logo->setPixmap(AppIcon::create(96).pixmap(40, 40));
    logo->setScaledContents(true);

    auto *titleBox = new QVBoxLayout;
    titleBox->setSpacing(2);
    m_titleLabel = new QLabel(tr("Codex Proxy Switcher"), header);
    m_titleLabel->setObjectName(QStringLiteral("Title"));
    auto *subtitle = new QLabel(tr("为 Codex 桌面端单独选择网络启动方式，不改系统全局代理"), header);
    subtitle->setObjectName(QStringLiteral("Subtitle"));
    titleBox->addWidget(m_titleLabel);
    titleBox->addWidget(subtitle);

    m_platformBadge = new QLabel(m_launcher->platformName(), header);
    m_platformBadge->setObjectName(QStringLiteral("Badge"));

    headerLayout->addWidget(logo);
    headerLayout->addLayout(titleBox, 1);
    headerLayout->addWidget(m_platformBadge, 0, Qt::AlignTop);
    root->addWidget(header);

    auto *body = new QVBoxLayout;
    body->setContentsMargins(20, 16, 20, 16);
    body->setSpacing(14);
    root->addLayout(body, 1);

    // ---- 代理预设 ----
    auto *presetCard = new QFrame(this);
    presetCard->setObjectName(QStringLiteral("Card"));
    auto *presetLayout = new QVBoxLayout(presetCard);
    presetLayout->setContentsMargins(16, 14, 16, 14);
    presetLayout->setSpacing(10);

    auto *presetTitle = new QLabel(tr("代理预设"), presetCard);
    presetTitle->setObjectName(QStringLiteral("CardTitle"));
    presetLayout->addWidget(presetTitle);

    auto *presetRow = new QHBoxLayout;
    presetRow->setSpacing(8);
    m_presetCombo = new QComboBox(presetCard);
    m_presetCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_newPresetButton = new QPushButton(tr("新建"), presetCard);
    m_deletePresetButton = new QPushButton(tr("删除"), presetCard);
    presetRow->addWidget(m_presetCombo, 1);
    presetRow->addWidget(m_newPresetButton);
    presetRow->addWidget(m_deletePresetButton);
    presetLayout->addLayout(presetRow);

    auto *fieldRow = new QHBoxLayout;
    fieldRow->setSpacing(8);
    m_hostEdit = new QLineEdit(presetCard);
    m_hostEdit->setPlaceholderText(QStringLiteral("127.0.0.1"));
    m_hostEdit->setFixedWidth(140);
    m_portSpin = new QSpinBox(presetCard);
    m_portSpin->setRange(1, 65535);
    m_portSpin->setFixedWidth(100);
    m_noProxyEdit = new QLineEdit(presetCard);
    m_noProxyEdit->setPlaceholderText(QStringLiteral("localhost,127.0.0.1,::1"));
    auto *saveButton = new QPushButton(tr("保存"), presetCard);

    fieldRow->addWidget(new QLabel(tr("地址"), presetCard));
    fieldRow->addWidget(m_hostEdit);
    fieldRow->addWidget(new QLabel(tr("端口"), presetCard));
    fieldRow->addWidget(m_portSpin);
    fieldRow->addWidget(new QLabel(tr("NO_PROXY"), presetCard));
    fieldRow->addWidget(m_noProxyEdit, 1);
    fieldRow->addWidget(saveButton);
    presetLayout->addLayout(fieldRow);

    auto *hint = new QLabel(tr("仅作用于本工具启动的 Codex 进程；不修改系统全局代理，也不写系统级环境变量。"),
                            presetCard);
    hint->setObjectName(QStringLiteral("Hint"));
    hint->setWordWrap(true);
    presetLayout->addWidget(hint);
    body->addWidget(presetCard);

    // ---- 启动目标 ----
    auto *targetCard = new QFrame(this);
    targetCard->setObjectName(QStringLiteral("Card"));
    auto *targetLayout = new QVBoxLayout(targetCard);
    targetLayout->setContentsMargins(16, 14, 16, 14);
    targetLayout->setSpacing(8);

    // 一行三件：目标下拉框（最左，占原“启动目标”标题的位置）+ 只读路径框（撑满剩余）+ 重新检测
    auto *targetHeader = new QHBoxLayout;
    targetHeader->setSpacing(8);

    m_manualCombo = new QComboBox(targetCard);
    m_manualCombo->setMinimumWidth(160);
    m_manualCombo->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_manualCombo->setToolTip(tr("系统默认按常规位置探测；也可手动指定可执行文件或安装目录"));

    m_pathEdit = new QLineEdit(targetCard);
    m_pathEdit->setObjectName(QStringLiteral("PathReadout"));
    m_pathEdit->setReadOnly(true);
    m_pathEdit->setPlaceholderText(tr("检测中…"));
    m_pathEdit->setToolTip(tr("当前实际使用的 Codex 路径（只读，可选中复制）"));
    m_pathEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_refreshButton = new QPushButton(tr("重新检测"), targetCard);

    targetHeader->addWidget(m_manualCombo);
    targetHeader->addWidget(m_pathEdit, 1);
    targetHeader->addWidget(m_refreshButton);
    targetLayout->addLayout(targetHeader);
    body->addWidget(targetCard);

    // ---- 启动按钮 ----
    auto *actionCard = new QFrame(this);
    actionCard->setObjectName(QStringLiteral("Card"));
    auto *actionLayout = new QHBoxLayout(actionCard);
    actionLayout->setContentsMargins(16, 14, 16, 14);
    actionLayout->setSpacing(12);

    // 颜色与原来相反：原生=青，代理=蓝（代理为默认主操作）
    m_nativeButton = new QPushButton(tr("原生启动"), actionCard);
    m_nativeButton->setObjectName(QStringLiteral("Accent"));
    m_nativeButton->setMinimumHeight(46);
    m_nativeButton->setToolTip(tr("不注入任何代理变量，按系统默认网络环境启动"));

    m_proxyButton = new QPushButton(tr("代理启动"), actionCard);
    m_proxyButton->setObjectName(QStringLiteral("Primary"));
    m_proxyButton->setMinimumHeight(46);
    m_proxyButton->setToolTip(tr("用当前预设注入 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY"));

    actionLayout->addWidget(m_nativeButton, 1);
    actionLayout->addWidget(m_proxyButton, 1);

#if defined(Q_OS_WIN)
    // ---- 终端（仅 Windows）----
    // 用 QGroupBox 自带的标题画在边框上，不在框内单独放一行“终端”标签
    auto *termBox = new QGroupBox(tr("终端"), this);
    termBox->setObjectName(QStringLiteral("TermBox"));
    m_termGroup = termBox;

    auto *termLayout = new QVBoxLayout(termBox);
    termLayout->setContentsMargins(14, 12, 14, 12);
    termLayout->setSpacing(8);

    auto *termRow1 = new QHBoxLayout;
    termRow1->setSpacing(8);
    m_browseTermButton = new QPushButton(tr("浏览目录"), termBox);
    m_browseTermButton->setFixedHeight(30);
    m_termPathEdit = new QLineEdit(termBox);
    m_termPathEdit->setReadOnly(true);
    m_termPathEdit->setFixedHeight(30);
    m_termPathEdit->setPlaceholderText(QDir::toNativeSeparators(QDir::homePath()));
    m_termPathEdit->setToolTip(tr("终端在此目录打开（只读，可选中复制）；留空则用用户主目录"));
    termRow1->addWidget(m_browseTermButton);
    termRow1->addWidget(m_termPathEdit, 1);
    termLayout->addLayout(termRow1);

    auto *termRow2 = new QHBoxLayout;
    termRow2->setSpacing(8);
    m_termProxyCheck = new QCheckBox(tr("含代理"), termBox);
    m_termProxyCheck->setChecked(true);  // 默认带代理
    m_termProxyCheck->setToolTip(
        tr("勾选后，新终端标签内先用 set 写好 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY / NO_PROXY 再交回交互"));
    m_termLaunchButton = new QPushButton(tr("启动终端"), termBox);
    m_termLaunchButton->setFixedHeight(32);
    m_termLaunchButton->setToolTip(tr("以默认 profile（Windows PowerShell）在该目录打开终端，普通权限"));
    m_termAdminButton = new QPushButton(tr("启动终端-管理"), termBox);
    m_termAdminButton->setFixedHeight(32);
    m_termAdminButton->setToolTip(tr("同上，但以管理员身份启动（会弹 UAC）"));
    termRow2->addWidget(m_termProxyCheck);
    termRow2->addStretch(1);
    termRow2->addWidget(m_termLaunchButton, 1);
    termRow2->addWidget(m_termAdminButton, 1);
    termLayout->addLayout(termRow2);

    termBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
#endif

    body->addWidget(actionCard);

#if defined(Q_OS_WIN)
    body->addWidget(termBox);
#endif

    // ---- 日志 ----
    auto *logCard = new QFrame(this);
    logCard->setObjectName(QStringLiteral("Card"));
    auto *logLayout = new QVBoxLayout(logCard);
    logLayout->setContentsMargins(16, 14, 16, 14);
    logLayout->setSpacing(8);

    auto *logTitle = new QLabel(tr("运行日志"), logCard);
    logTitle->setObjectName(QStringLiteral("CardTitle"));
    m_logView = new QPlainTextEdit(logCard);
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(500);
    m_logView->setMinimumHeight(120);
    logLayout->addWidget(logTitle);
    logLayout->addWidget(m_logView, 1);
    body->addWidget(logCard, 1);

    // ---- 底部状态栏 ----
    auto *footer = new QFrame(this);
    footer->setObjectName(QStringLiteral("Footer"));
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(20, 12, 20, 14);
    footerLayout->setSpacing(10);

    m_statusLabel = new QLabel(tr("就绪"), footer);
    m_statusLabel->setObjectName(QStringLiteral("Status"));

    m_trayCheck = new QCheckBox(tr("最小化到托盘"), footer);
    m_trayCheck->setChecked(m_settings.closeToTray);
    m_trayCheck->setToolTip(tr("关闭窗口时隐藏到托盘继续运行"));

    m_autostartCheck = new QCheckBox(tr("开机自启"), footer);
    m_autostartCheck->setEnabled(AutoStart::isSupported());
    m_autostartCheck->setChecked(AutoStart::isEnabled());
    m_autostartCheck->setToolTip(AutoStart::description());

    // 复选框的字体/颜色用代码设置，不写进全局 QSS：
    // 一旦有样式规则命中 QCheckBox，QStyleSheetStyle 会接管 indicator，
    // 勾选态就退化成没有对勾的纯色方块。
    for (QCheckBox *box : {m_trayCheck, m_autostartCheck}) {
        QFont f = box->font();
        f.setPointSizeF(9.0);
        box->setFont(f);
        QPalette pal = box->palette();
        pal.setColor(QPalette::WindowText, QColor(QStringLiteral("#64748B")));
        pal.setColor(QPalette::ButtonText, QColor(QStringLiteral("#64748B")));
        box->setPalette(pal);
    }

    m_shortcutButton = new QPushButton(tr("快捷方式"), footer);
    m_shortcutButton->setToolTip(tr("在桌面创建本工具的快捷方式"));
    m_quitButton = new QPushButton(tr("退出"), footer);

    footerLayout->addWidget(m_statusLabel);
    footerLayout->addStretch(1);
    footerLayout->addWidget(m_trayCheck);
    footerLayout->addWidget(m_autostartCheck);
    footerLayout->addWidget(m_shortcutButton);
    footerLayout->addWidget(m_quitButton);
    root->addWidget(footer);

    // ---- 信号连接（放在初始状态设置之后，避免初始化时误触发写操作）----
    connect(m_presetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onPresetChanged);
    connect(m_newPresetButton, &QPushButton::clicked, this, &MainWindow::onNewPreset);
    connect(m_deletePresetButton, &QPushButton::clicked, this, &MainWindow::onDeletePreset);
    connect(saveButton, &QPushButton::clicked, this, &MainWindow::onSaveSettings);

    connect(m_nativeButton, &QPushButton::clicked, this, &MainWindow::launchNative);
    connect(m_proxyButton, &QPushButton::clicked, this, &MainWindow::launchProxy);
    connect(m_refreshButton, &QPushButton::clicked, this, &MainWindow::refreshTarget);
    connect(m_manualCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onManualTargetChanged);

#if defined(Q_OS_WIN)
    if (m_browseTermButton) {
        connect(m_browseTermButton, &QPushButton::clicked, this, &MainWindow::onBrowseTerminalDir);
        connect(m_termLaunchButton, &QPushButton::clicked, this, &MainWindow::onLaunchTerminal);
        connect(m_termAdminButton, &QPushButton::clicked, this, &MainWindow::onLaunchTerminalAdmin);
    }
#endif

    connect(m_trayCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.closeToTray = on;
        m_settings.save();
    });
    connect(m_autostartCheck, &QCheckBox::toggled, this, &MainWindow::onAutostartToggled);

    connect(m_shortcutButton, &QPushButton::clicked, this, &MainWindow::onCreateShortcut);
    connect(m_quitButton, &QPushButton::clicked, this, &MainWindow::onQuit);
}

void MainWindow::applyStyle()
{
    setStyleSheet(QString::fromUtf8(R"QSS(
QWidget {
    font-family: "Microsoft YaHei UI", "PingFang SC", "Noto Sans CJK SC", "Segoe UI", sans-serif;
    font-size: 13px;
    color: #0F172A;
}
QWidget#Root { background: #F4F6FA; }
QFrame#Header { background: #FFFFFF; border: none; border-bottom: 1px solid #E5EAF2; }
QFrame#Footer { background: #FFFFFF; border: none; border-top: 1px solid #E5EAF2; }
QLabel#Title { font-size: 17px; font-weight: 600; color: #0F172A; }
QLabel#Subtitle { font-size: 12px; color: #64748B; }
QLabel#Badge {
    font-size: 11px; color: #2563EB; background: #E8F0FE;
    border-radius: 10px; padding: 3px 10px;
}
QFrame#Card { background: #FFFFFF; border: 1px solid #E5EAF2; border-radius: 12px; }
QLabel#CardTitle { font-size: 12px; font-weight: 600; color: #475569; }
QLabel#Hint { font-size: 11px; color: #94A3B8; }
QLineEdit#PathReadout {
    font-family: "Cascadia Mono", "Consolas", "Menlo", monospace;
    font-size: 12px; color: #0F172A; background: #F8FAFC;
}
QLineEdit#PathReadout:focus { border-color: #93B4F0; }
QGroupBox#TermBox {
    border: 1px solid #E2E8F0; border-radius: 10px;
    margin-top: 10px;
    background: #FBFCFE;
}
QGroupBox#TermBox::title {
    subcontrol-origin: margin; subcontrol-position: top left;
    left: 12px; padding: 0 4px;
    color: #64748B; font-size: 12px; font-weight: 600;
}
QLabel#Status { font-size: 12px; color: #475569; }
QLineEdit, QSpinBox, QComboBox {
    border: 1px solid #D6DEE9; border-radius: 8px;
    padding: 6px 10px; background: #FFFFFF; color: #0F172A;
}
QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: #2563EB; }
QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled { background: #F3F5F9; color: #94A3B8; }
QComboBox::drop-down { border: none; width: 22px; }
QComboBox QAbstractItemView {
    border: 1px solid #D6DEE9; border-radius: 8px; background: #FFFFFF;
    selection-background-color: #E8F0FE; selection-color: #1D4ED8;
    padding: 4px;
}
QPushButton {
    border: 1px solid #D6DEE9; border-radius: 8px;
    padding: 7px 14px; background: #FFFFFF; color: #1E293B;
}
QPushButton:hover { background: #F6F9FF; border-color: #B9CBE8; }
QPushButton:pressed { background: #EDF3FE; }
QPushButton:disabled { color: #A8B3C4; background: #F3F5F9; border-color: #E3E8F0; }
QPushButton#Primary {
    background: #2563EB; color: #FFFFFF; border: none; font-size: 14px; font-weight: 600;
}
QPushButton#Primary:hover { background: #1D4ED8; }
QPushButton#Primary:pressed { background: #1E40AF; }
QPushButton#Primary:disabled { background: #AAC1F4; color: #F8FAFF; }
QPushButton#Accent {
    background: #0EA5E9; color: #FFFFFF; border: none; font-size: 14px; font-weight: 600;
}
QPushButton#Accent:hover { background: #0284C7; }
QPushButton#Accent:pressed { background: #0369A1; }
QPushButton#Accent:disabled { background: #A7D9F2; color: #F8FAFF; }
QPlainTextEdit {
    background: #0B1220; color: #CBD5E1; border: 1px solid #1E293B;
    border-radius: 10px; padding: 8px;
    font-family: "Cascadia Mono", "Consolas", "Menlo", monospace; font-size: 11px;
}
)QSS"));
}

void MainWindow::setupTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    m_tray = new QSystemTrayIcon(AppIcon::create(64), this);
    m_tray->setToolTip(tr("Codex Proxy Switcher"));

    auto *menu = new QMenu(this);
    menu->addAction(tr("显示主界面"), this, &QWidget::showNormal);
    menu->addSeparator();
    menu->addAction(tr("原生启动"), this, &MainWindow::launchNative);
    menu->addAction(tr("代理启动"), this, &MainWindow::launchProxy);

    m_presetMenu = menu->addMenu(tr("切换预设"));
    menu->addSeparator();
    menu->addAction(tr("退出"), this, &MainWindow::onQuit);

    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, &MainWindow::onTrayActivated);
    m_tray->show();

    rebuildTrayPresetMenu();
}

// ---------------------------------------------------------------------------
// 预设管理
// ---------------------------------------------------------------------------

void MainWindow::reloadPresetCombo(int selectIndex)
{
    QSignalBlocker blocker(m_presetCombo);

    m_presetCombo->clear();
    for (const ProxyPreset &p : m_settings.presets)
        m_presetCombo->addItem(QStringLiteral("%1  ·  %2:%3").arg(p.name, p.host).arg(p.port));

    int index = selectIndex;
    if (index < 0 || index >= m_settings.presets.size())
        index = 0;

    m_settings.activePreset = index;
    m_presetCombo->setCurrentIndex(index);

    loadPresetIntoFields(index);
}

void MainWindow::loadPresetIntoFields(int index)
{
    if (index < 0 || index >= m_settings.presets.size())
        return;

    const ProxyPreset &p = m_settings.presets.at(index);
    m_hostEdit->setText(p.host);
    m_portSpin->setValue(p.port);
    m_noProxyEdit->setText(p.noProxy);
}

void MainWindow::syncFieldsToPreset()
{
    ProxyPreset &p = m_settings.activeMutable();

    const QString host = m_hostEdit->text().trimmed();
    p.host = host.isEmpty() ? QStringLiteral("127.0.0.1") : host;
    p.port = m_portSpin->value();
    p.noProxy = m_noProxyEdit->text().trimmed();

    const int current = m_presetCombo->currentIndex();
    if (current >= 0) {
        QSignalBlocker blocker(m_presetCombo);
        m_presetCombo->setItemText(current,
                                   QStringLiteral("%1  ·  %2:%3").arg(p.name, p.host).arg(p.port));
    }
}

void MainWindow::onPresetChanged(int index)
{
    if (index < 0 || index >= m_settings.presets.size())
        return;

    m_settings.activePreset = index;
    loadPresetIntoFields(index);
    m_settings.save();

    for (int i = 0; i < m_presetActions.size(); ++i)
        m_presetActions.at(i)->setChecked(i == index);

    m_statusLabel->setText(tr("当前预设：%1").arg(m_settings.presets.at(index).name));
}

void MainWindow::onNewPreset()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("新建预设"),
                                               tr("预设名称（例如：公司代理、本地 Clash）："),
                                               QLineEdit::Normal,
                                               tr("新预设"), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;

    ProxyPreset p;
    p.name = name;
    const QString host = m_hostEdit->text().trimmed();
    p.host = host.isEmpty() ? QStringLiteral("127.0.0.1") : host;
    p.port = m_portSpin->value();
    p.noProxy = m_noProxyEdit->text().trimmed();

    m_settings.presets.append(p);
    m_settings.activePreset = m_settings.presets.size() - 1;
    m_settings.save();

    reloadPresetCombo(m_settings.activePreset);
    rebuildTrayPresetMenu();

    appendLog(tr("已新建预设：%1（%2）").arg(p.name, p.url()));
    m_statusLabel->setText(tr("已新建预设：%1").arg(p.name));
}

void MainWindow::onDeletePreset()
{
    if (m_settings.presets.size() <= 1) {
        QMessageBox::information(this, tr("删除预设"), tr("至少需要保留一个预设。"));
        return;
    }

    const int index = m_settings.activePreset;
    if (index < 0 || index >= m_settings.presets.size())
        return;

    const QString name = m_settings.presets.at(index).name;
    const auto answer = QMessageBox::question(this, tr("删除预设"),
                                              tr("确认删除预设「%1」？").arg(name),
                                              QMessageBox::Yes | QMessageBox::No,
                                              QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_settings.presets.removeAt(index);
    m_settings.activePreset = qBound(0, index, m_settings.presets.size() - 1);
    m_settings.save();

    reloadPresetCombo(m_settings.activePreset);
    rebuildTrayPresetMenu();

    appendLog(tr("已删除预设：%1").arg(name));
    m_statusLabel->setText(tr("已删除预设：%1").arg(name));
}

void MainWindow::rebuildTrayPresetMenu()
{
    if (!m_presetMenu)
        return;

    m_presetMenu->clear();
    m_presetActions.clear();

    for (int i = 0; i < m_settings.presets.size(); ++i) {
        const ProxyPreset &p = m_settings.presets.at(i);
        auto *action = m_presetMenu->addAction(
            QStringLiteral("%1  ·  %2:%3").arg(p.name, p.host).arg(p.port));
        action->setCheckable(true);
        action->setChecked(i == m_settings.activePreset);
        m_presetActions.append(action);

        connect(action, &QAction::triggered, this, [this, i]() {
            if (i >= 0 && i < m_settings.presets.size())
                m_presetCombo->setCurrentIndex(i);
        });
    }

    m_presetMenu->setEnabled(!m_settings.presets.isEmpty());
}

// ---------------------------------------------------------------------------
// 启动流程
// ---------------------------------------------------------------------------

ProxyConfig MainWindow::currentProxyConfig() const
{
    return m_settings.active().toConfig();
}

void MainWindow::refreshTarget()
{
    if (m_targetWatcher->isRunning())
        return;

    m_pathEdit->setText(tr("检测中…"));
    m_refreshButton->setEnabled(false);

    PlatformLauncher *launcher = m_launcher;
    m_targetWatcher->setFuture(QtConcurrent::run([launcher]() { return launcher->refreshTarget(); }));
}

void MainWindow::onTargetFinished()
{
    m_refreshButton->setEnabled(true);

    const bool ok = m_targetWatcher->result();
    m_lastTargetText = m_launcher->targetDescription();

    // 状态描述后面带的“（手动指定）”之类的注解不进路径框，方便直接复制路径
    QString shown = m_lastTargetText;
    const int cut = shown.lastIndexOf(tr("（"));
    if (cut > 0)
        shown = shown.left(cut).trimmed();
    m_pathEdit->setText(shown);
    m_pathEdit->setCursorPosition(0);

    if (ok)
        appendLog(tr("检测到启动目标：%1").arg(m_lastTargetText));
    else
        appendLog(tr("未检测到启动目标：%1").arg(m_lastTargetText), true);
}

void MainWindow::startLaunch(LaunchMode mode)
{
    if (m_busy)
        return;

    // 启动前把界面上的编辑同步进预设，保证“所见即所用”
    syncFieldsToPreset();
    m_settings.save();

    m_busy = true;
    setBusy(true);

    const bool proxy = (mode == LaunchMode::Proxy);
    if (proxy)
        appendLog(tr("以代理模式启动 Codex（预设：%1，%2）")
                      .arg(m_settings.active().name, m_settings.active().url()));
    else
        appendLog(tr("以原生模式启动 Codex（不注入代理）"));

    m_statusLabel->setText(tr("正在启动 Codex…"));

    m_settings.lastMode = proxy ? 1 : 0;
    m_settings.save();

    PlatformLauncher *launcher = m_launcher;
    const ProxyConfig cfg = currentProxyConfig();
    m_launchWatcher->setFuture(QtConcurrent::run([launcher, mode, cfg]() {
        return launcher->launch(mode, cfg);
    }));
}

void MainWindow::launchNative()
{
    startLaunch(LaunchMode::Native);
}

void MainWindow::launchProxy()
{
    startLaunch(LaunchMode::Proxy);
}

void MainWindow::onLaunchFinished()
{
    const LaunchResult result = m_launchWatcher->result();

    for (const QString &line : result.log)
        appendLog(line);
    appendLog(result.message, !result.ok);

    m_statusLabel->setText(result.ok ? tr("已发出启动指令") : tr("启动失败"));
    m_busy = false;
    setBusy(false);

    if (!result.ok)
        notify(tr("启动失败"), result.message);
}

void MainWindow::onSaveSettings()
{
    syncFieldsToPreset();

    if (m_settings.save()) {
        appendLog(tr("已保存预设「%1」→ %2")
                      .arg(m_settings.active().name, m_settings.active().url()));
        m_statusLabel->setText(tr("设置已保存"));
    } else {
        appendLog(tr("保存失败：%1").arg(AppSettings::filePath()), true);
        m_statusLabel->setText(tr("保存失败"));
    }
}

// ---------------------------------------------------------------------------
// 开机自启 / 快捷方式
// ---------------------------------------------------------------------------

void MainWindow::onAutostartToggled(bool enabled)
{
    QString error;
    if (!AutoStart::setEnabled(enabled, &error)) {
        appendLog(tr("设置开机自启失败：%1").arg(error), true);
        m_statusLabel->setText(tr("开机自启设置失败"));

        QSignalBlocker blocker(m_autostartCheck);
        m_autostartCheck->setChecked(!enabled);
        return;
    }

    if (enabled) {
        appendLog(tr("已开启开机自启：%1").arg(AutoStart::description()));
        m_statusLabel->setText(tr("已开启开机自启"));
    } else {
        appendLog(tr("已关闭开机自启"));
        m_statusLabel->setText(tr("已关闭开机自启"));
    }
}

void MainWindow::onCreateShortcut()
{
    QString error;
    if (createDesktopShortcut(&error)) {
        appendLog(tr("已创建桌面快捷方式：%1").arg(desktopShortcutTarget()));
        m_statusLabel->setText(tr("快捷方式已创建"));
    } else {
        appendLog(tr("创建快捷方式失败：%1").arg(error), true);
        m_statusLabel->setText(tr("快捷方式创建失败"));
    }
}

// ---------------------------------------------------------------------------
// 启动目标：系统默认 / 自定义
// ---------------------------------------------------------------------------

void MainWindow::rebuildTargetCombo()
{
    QSignalBlocker blocker(m_manualCombo);

    m_manualCombo->clear();
    m_manualCombo->addItem(tr("系统默认"), TargetSystemDefault);

    const QString manual = m_settings.manualCodexPath;
    int selected = 0;
    if (!manual.isEmpty()) {
        const QFileInfo fi(manual);
        const QString label = fi.fileName().isEmpty() ? manual : fi.fileName();
        m_manualCombo->addItem(tr("自定义：%1").arg(label), TargetCustomPath);
        m_manualCombo->setItemData(1, manual, Qt::ToolTipRole);
        selected = 1;
    }

    m_manualCombo->insertSeparator(m_manualCombo->count());
    m_manualCombo->addItem(tr("选择可执行文件…"), TargetPickFile);
    m_manualCombo->addItem(tr("选择安装目录…"), TargetPickDir);

    m_manualCombo->setCurrentIndex(selected);
}

void MainWindow::onManualTargetChanged(int index)
{
    if (index < 0)
        return;

    const int code = m_manualCombo->itemData(index).toInt();
    switch (code) {
    case TargetSystemDefault:
        if (!m_settings.manualCodexPath.isEmpty())
            onClearManualTarget();
        break;
    case TargetCustomPath:
        break;  // 已经选中自定义，无需动作
    case TargetPickFile:
        onChooseManualFile();
        break;
    case TargetPickDir:
        onChooseManualDir();
        break;
    default:
        break;  // 分隔符
    }
}

void MainWindow::onChooseManualFile()
{
    QString start = m_settings.manualCodexPath;
    if (start.isEmpty()) {
        start = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
        if (start.isEmpty())
            start = QDir::homePath();
    }

    const QString path = QFileDialog::getOpenFileName(
        this, tr("选择 Codex 可执行文件"), start,
        tr("程序 (*.exe *.app);;所有文件 (*)"));
    if (path.isEmpty())
        rebuildTargetCombo();  // 取消后回到原来的选中项
    else
        applyManualTarget(path);
}

void MainWindow::onChooseManualDir()
{
    const QString start = m_settings.manualCodexPath.isEmpty() ? QDir::homePath()
                                                              : m_settings.manualCodexPath;

    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("选择 Codex 安装目录（目录内需含 Codex.exe / Codex.app / codex）"), start);
    if (dir.isEmpty())
        rebuildTargetCombo();
    else
        applyManualTarget(dir);
}

void MainWindow::onClearManualTarget()
{
    m_settings.manualCodexPath.clear();
    m_settings.save();
    m_launcher->setManualTarget(QString());

    appendLog(tr("启动目标已切回系统默认（自动探测）"));
    m_statusLabel->setText(tr("已切回系统默认"));
    rebuildTargetCombo();
    refreshTarget();
}

void MainWindow::applyManualTarget(const QString &path)
{
    m_settings.manualCodexPath = path;
    m_settings.save();
    m_launcher->setManualTarget(path);

    appendLog(tr("已手动指定 Codex 位置：%1").arg(path));
    m_statusLabel->setText(tr("已手动指定位置"));
    rebuildTargetCombo();
    refreshTarget();
}

// ---------------------------------------------------------------------------
// 终端（仅 Windows）
// ---------------------------------------------------------------------------

QString MainWindow::terminalDir() const
{
    QString dir = m_termPathEdit ? m_termPathEdit->text().trimmed() : QString();
    if (dir.isEmpty())
        dir = QDir::homePath();
    return dir;
}

void MainWindow::onBrowseTerminalDir()
{
    const QString start = terminalDir();
    const QString dir = QFileDialog::getExistingDirectory(this, tr("选择终端打开目录"), start);
    if (dir.isEmpty())
        return;

    m_termPathEdit->setText(QDir::toNativeSeparators(dir));
    m_settings.termPath = dir;  // 记进配置，下次打开就是它
    m_settings.save();

    appendLog(tr("终端目录已设为：%1").arg(QDir::toNativeSeparators(dir)));
    m_statusLabel->setText(tr("已设置终端目录"));
}

void MainWindow::onLaunchTerminal()
{
    startTerminal(false);
}

void MainWindow::onLaunchTerminalAdmin()
{
    startTerminal(true);
}

void MainWindow::startTerminal(bool elevated)
{
#if defined(Q_OS_WIN)
    const QString dir = terminalDir();
    QString error;

    const bool withProxy = m_termProxyCheck && m_termProxyCheck->isChecked();
    QList<QPair<QString, QString>> env;
    if (withProxy) {
        const ProxyConfig cfg = currentProxyConfig();
        env << qMakePair(QStringLiteral("HTTP_PROXY"), cfg.url())
            << qMakePair(QStringLiteral("HTTPS_PROXY"), cfg.url())
            << qMakePair(QStringLiteral("ALL_PROXY"), cfg.url())
            << qMakePair(QStringLiteral("NO_PROXY"), cfg.noProxy);
    }

    if (spawnTerminal(dir, elevated, env, &error)) {
        appendLog(tr("%1：%2（%3）")
                      .arg(elevated ? tr("以管理员身份启动终端") : tr("启动终端"),
                           QDir::toNativeSeparators(dir),
                           withProxy ? tr("已写入代理 %1").arg(currentProxyConfig().url()) : tr("不含代理")));
        m_statusLabel->setText(elevated ? tr("已请求管理员终端") : tr("已启动终端"));
    } else {
        appendLog(error.isEmpty() ? tr("启动终端失败") : error, true);
        m_statusLabel->setText(tr("启动终端失败"));
    }
#else
    Q_UNUSED(elevated)
#endif
}

// ---------------------------------------------------------------------------
// 通用
// ---------------------------------------------------------------------------

void MainWindow::setBusy(bool busy)
{
    m_nativeButton->setEnabled(!busy);
    m_proxyButton->setEnabled(!busy);
    m_refreshButton->setEnabled(!busy);
    m_manualCombo->setEnabled(!busy);
    if (m_termGroup) {
        m_browseTermButton->setEnabled(!busy);
        m_termLaunchButton->setEnabled(!busy);
        m_termAdminButton->setEnabled(!busy);
        m_termProxyCheck->setEnabled(!busy);
    }
    m_presetCombo->setEnabled(!busy);
    m_newPresetButton->setEnabled(!busy);
    m_deletePresetButton->setEnabled(!busy);
    m_hostEdit->setEnabled(!busy);
    m_portSpin->setEnabled(!busy);
    m_noProxyEdit->setEnabled(!busy);
    m_shortcutButton->setEnabled(!busy);
}

void MainWindow::appendLog(const QString &line, bool isError)
{
    const QString stamp = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    m_logView->appendPlainText(QStringLiteral("[%1] %2%3")
                                   .arg(stamp, isError ? QStringLiteral("! ") : QString(), line));
}

void MainWindow::notify(const QString &title, const QString &body)
{
    if (m_tray && m_tray->isVisible())
        m_tray->showMessage(title, body, QSystemTrayIcon::Information, 5000);
}

void MainWindow::maybeFirstRun()
{
    // 登录自启时不弹任何对话框，避免开机被窗口挡在前面
    if (m_startMinimized)
        return;

    if (!m_settings.configured) {
        bool ok = false;
        const int port = QInputDialog::getInt(this, tr("首次配置"),
                                              tr("请输入本地代理端口（例如 7897、7890、9000）："),
                                              m_settings.active().port, 1, 65535, 1, &ok);
        if (ok) {
            m_portSpin->setValue(port);
            syncFieldsToPreset();
        }
        m_settings.configured = true;
        m_settings.save();
        appendLog(tr("首次配置完成，端口 %1").arg(m_settings.active().port));
    }

    if (!m_settings.shortcutOffered) {
        m_settings.shortcutOffered = true;
        m_settings.save();

        const auto answer = QMessageBox::question(this, tr("桌面快捷方式"),
                                                  tr("是否在桌面创建本工具的快捷方式？"),
                                                  QMessageBox::Yes | QMessageBox::No,
                                                  QMessageBox::Yes);
        if (answer == QMessageBox::Yes)
            onCreateShortcut();
    }
}

// ---------------------------------------------------------------------------
// 窗口与托盘
// ---------------------------------------------------------------------------

void MainWindow::onTrayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        showNormal();
        raise();
        activateWindow();
    }
}

void MainWindow::onQuit()
{
    m_quitting = true;
    if (m_tray)
        m_tray->hide();
    qApp->quit();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_busy) {
        event->ignore();
        return;
    }

    if (!m_quitting && m_settings.closeToTray && m_tray && m_tray->isVisible()) {
        hide();
        if (!m_trayHintShown) {
            m_trayHintShown = true;
            notify(tr("已最小化到托盘"), tr("程序仍在托盘运行，右键托盘图标可退出。"));
        }
        event->ignore();
        return;
    }

    event->accept();
    qApp->quit();
}