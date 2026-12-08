#-------------------------------------------------------------------------------
# codexStartPreProxy —— Codex Proxy Switcher 的 qmake 工程文件
#
# 说明：
#   源码放在同目录的 src 下，本文件只是给 qmake / Qt Creator
#   用的入口，功能与 CMakeLists.txt 完全等价（同一套源码）。
#   平时用 CMake 构建就行；需要 Qt Creator 直接打开或只想用 qmake 时才用这个文件。
#
# 用法（命令行，Windows + MinGW 套件）：
#   mkdir build-qmake
#   cd build-qmake
#   C:\dev_tools\qt\6.11.3\mingw_64\bin\qmake.exe ..\codexStartPreProxy.pro
#   C:\dev_tools\qt\Tools\mingw1310_64\bin\mingw32-make.exe -j
#   产物：build-qmake\bin\CodexProxySwitcher.exe
#
# Qt Creator：直接「打开文件」选本文件，选 mingw_64 套件即可编译运行。
#-------------------------------------------------------------------------------

QT += widgets network concurrent

TEMPLATE = app
TARGET   = CodexProxySwitcher
VERSION  = 0.4.0

CONFIG += c++17
CONFIG -= console

# 源码目录（本 .pro 与工程目录同级）
SRC = $$PWD/src

INCLUDEPATH += $$SRC

SOURCES += \
    $$SRC/main.cpp \
    $$SRC/cli.cpp \
    $$SRC/mainwindow.cpp \
    $$SRC/settings.cpp \
    $$SRC/launcher.cpp \
    $$SRC/launcher_win.cpp \
    $$SRC/launcher_mac.cpp \
    $$SRC/launcher_linux.cpp \
    $$SRC/autostart.cpp \
    $$SRC/shortcut.cpp \
    $$SRC/appicon.cpp

HEADERS += \
    $$SRC/cli.h \
    $$SRC/mainwindow.h \
    $$SRC/settings.h \
    $$SRC/launcher.h \
    $$SRC/autostart.h \
    $$SRC/shortcut.h \
    $$SRC/appicon.h

# 构建产物集中到 bin 目录，不污染源码树
DESTDIR     = $$OUT_PWD/bin
OBJECTS_DIR = $$OUT_PWD/obj
MOC_DIR     = $$OUT_PWD/moc
RCC_DIR     = $$OUT_PWD/rcc
UI_DIR      = $$OUT_PWD/ui

#--------------------------------------------------------------------------
# Windows
#--------------------------------------------------------------------------
win32 {
    # GUI 子系统：命令行模式靠 AttachConsole 接回父控制台，不需要控制台窗口
    CONFIG += windows

    LIBS += -lole32 -lshell32 -ladvapi32 -luser32

    QMAKE_TARGET_PRODUCT     = Codex Proxy Switcher
    QMAKE_TARGET_DESCRIPTION = Launch Codex with or without a proxy
    QMAKE_TARGET_COMPANY     = Codex Proxy Switcher

    msvc {
        QMAKE_CXXFLAGS += /utf-8
    }

    # 和 CMake 版保持一致：不依赖外部 libgcc/libstdc++ DLL
    win32-g++ {
        QMAKE_LFLAGS += -static-libgcc -static-libstdc++
        QMAKE_CXXFLAGS += -fexec-charset=UTF-8
    }
}

#--------------------------------------------------------------------------
# macOS
#--------------------------------------------------------------------------
macx {
    CONFIG += app_bundle
    QMAKE_INFO_PLIST = $$PWD/packaging/Info.plist.in
    LIBS += -framework CoreFoundation
}

#--------------------------------------------------------------------------
# Linux
#--------------------------------------------------------------------------
unix:!macx {
    # 无桌面端，后端是「终端 + 脚本」，不需要额外库
}

DISTFILES += \
    $$PWD/README.md \
    $$PWD/LICENSE