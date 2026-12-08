#pragma once

#include <QFutureWatcher>
#include <QList>
#include <QSystemTrayIcon>
#include <QWidget>

#include "launcher.h"
#include "settings.h"

class QAction;
class QCheckBox;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

class MainWindow : public QWidget
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // 由 main() 在 show() 之前调用：登录自启时不弹窗口，直接驻留托盘
    void setStartMinimized(bool minimized);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void refreshTarget();
    void onTargetFinished();
    void launchNative();
    void launchProxy();
    void onLaunchFinished();

    void onPresetChanged(int index);
    void onNewPreset();
    void onDeletePreset();
    void onSaveSettings();

    void onAutostartToggled(bool enabled);
    void onCreateShortcut();
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);
    void onQuit();

    // 启动目标（系统默认 / 自定义）+ 终端
    void onManualTargetChanged(int index);
    void onBrowseTerminalDir();
    void onLaunchTerminal();
    void onLaunchTerminalAdmin();

    void onChooseManualFile();
    void onChooseManualDir();
    void onClearManualTarget();

private:
    void buildUi();
    void applyStyle();
    void setupTray();
    void startLaunch(LaunchMode mode);
    void appendLog(const QString &line, bool isError = false);
    void setBusy(bool busy);
    void maybeFirstRun();
    void notify(const QString &title, const QString &body);

    void reloadPresetCombo(int selectIndex);
    void loadPresetIntoFields(int index);
    void syncFieldsToPreset();
    void rebuildTrayPresetMenu();
    void applyManualTarget(const QString &path);
    void rebuildTargetCombo();
    QString terminalDir() const;
    void startTerminal(bool elevated);
    ProxyConfig currentProxyConfig() const;

    AppSettings       m_settings;
    PlatformLauncher *m_launcher = nullptr;

    QFutureWatcher<bool>         *m_targetWatcher = nullptr;
    QFutureWatcher<LaunchResult> *m_launchWatcher = nullptr;

    QLabel         *m_titleLabel = nullptr;
    QLabel         *m_platformBadge = nullptr;
    QLabel         *m_statusLabel = nullptr;

    // 启动目标一行：下拉框 + 只读路径框 + 重新检测
    QComboBox      *m_manualCombo = nullptr;
    QLineEdit      *m_pathEdit = nullptr;

    // 终端（仅 Windows 显示）
    QGroupBox      *m_termGroup = nullptr;
    QLineEdit      *m_termPathEdit = nullptr;
    QCheckBox      *m_termProxyCheck = nullptr;
    QPushButton    *m_browseTermButton = nullptr;
    QPushButton    *m_termLaunchButton = nullptr;
    QPushButton    *m_termAdminButton = nullptr;

    QComboBox      *m_presetCombo = nullptr;
    QLineEdit      *m_hostEdit = nullptr;
    QSpinBox       *m_portSpin = nullptr;
    QLineEdit      *m_noProxyEdit = nullptr;

    QPlainTextEdit *m_logView = nullptr;
    QPushButton    *m_nativeButton = nullptr;
    QPushButton    *m_proxyButton = nullptr;
    QPushButton    *m_refreshButton = nullptr;
    QPushButton    *m_newPresetButton = nullptr;
    QPushButton    *m_deletePresetButton = nullptr;
    QPushButton    *m_shortcutButton = nullptr;
    QPushButton    *m_quitButton = nullptr;
    QCheckBox      *m_trayCheck = nullptr;
    QCheckBox      *m_autostartCheck = nullptr;

    QSystemTrayIcon *m_tray = nullptr;
    QMenu           *m_presetMenu = nullptr;
    QList<QAction *> m_presetActions;

    QString m_lastTargetText = QStringLiteral("尚未检测");
    bool    m_busy = false;
    bool    m_quitting = false;
    bool    m_trayHintShown = false;
    bool    m_startMinimized = false;
};