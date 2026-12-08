#include <QApplication>
#include <QCoreApplication>
#include <QDebug>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSystemTrayIcon>

#include "appicon.h"
#include "cli.h"
#include "mainwindow.h"

int main(int argc, char *argv[])
{
    // 命令行模式：不创建 QApplication，也就不需要图形平台插件
    if (Cli::looksLikeCli(argc, argv)) {
        QCoreApplication cliApp(argc, argv);
        QCoreApplication::setApplicationName(QStringLiteral("CodexProxySwitcher"));
        QCoreApplication::setApplicationVersion(QStringLiteral("0.0.1"));
        return Cli::run(QCoreApplication::arguments());
    }

    QApplication app(argc, argv);

    QApplication::setApplicationName(QStringLiteral("CodexProxySwitcher"));
    QApplication::setApplicationDisplayName(QStringLiteral("Codex Proxy Switcher"));
    QApplication::setApplicationVersion(QStringLiteral("0.0.1"));
    // 刻意不设置 organizationName：Windows 下配置目录保持 %APPDATA%\CodexProxySwitcher
    QApplication::setWindowIcon(AppIcon::create(256));
    QApplication::setQuitOnLastWindowClosed(false);

    // --minimized：开机自启时使用，只驻留托盘、不弹窗口
    const QStringList args = QCoreApplication::arguments();
    const bool startMinimized = args.contains(QStringLiteral("--minimized"));

    // 单实例：第二个实例只负责唤起已有窗口
    const QString serverName = QStringLiteral("CodexProxySwitcher.single");
    {
        QLocalSocket probe;
        probe.connectToServer(serverName);
        if (probe.waitForConnected(300)) {
            if (!startMinimized) {
                probe.write("show");
                probe.flush();
                probe.waitForBytesWritten(300);
            }
            probe.disconnectFromServer();
            return 0;
        }
    }
    QLocalServer::removeServer(serverName);
    QLocalServer server;
    server.listen(serverName);  // 监听失败不阻断主流程

    MainWindow window;
    window.setStartMinimized(startMinimized);

    QObject::connect(&server, &QLocalServer::newConnection, &window, [&server, &window]() {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QLocalSocket::deleteLater);
            socket->readAll();
            socket->disconnectFromServer();
        }
        window.showNormal();
        window.raise();
        window.activateWindow();
    });

    const bool trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    if (!trayAvailable) {
        qInfo("系统托盘不可用，程序将以普通窗口模式运行");
    }

    // 无托盘时不能静默启动，否则窗口会“消失”
    if (!startMinimized || !trayAvailable)
        window.show();

    return app.exec();
}