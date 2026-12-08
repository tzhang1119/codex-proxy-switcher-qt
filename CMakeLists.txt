cmake_minimum_required(VERSION 3.19)

project(CodexProxySwitcher
    VERSION 0.4.0
    DESCRIPTION "Cross-platform launcher for Codex Desktop with native / proxy startup modes"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Concurrent Network)
qt_standard_project_setup()

set(PROJECT_SOURCES
    src/main.cpp
    src/cli.h
    src/cli.cpp
    src/mainwindow.h
    src/mainwindow.cpp
    src/settings.h
    src/settings.cpp
    src/appicon.h
    src/appicon.cpp
    src/autostart.h
    src/autostart.cpp
    src/launcher.h
    src/launcher.cpp
    src/launcher_win.cpp
    src/launcher_mac.cpp
    src/launcher_linux.cpp
    src/shortcut.h
    src/shortcut.cpp
)

qt_add_executable(CodexProxySwitcher ${PROJECT_SOURCES})

target_include_directories(CodexProxySwitcher PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(CodexProxySwitcher PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Network)

set_target_properties(CodexProxySwitcher PROPERTIES
    OUTPUT_NAME "CodexProxySwitcher"
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_BUNDLE_NAME "Codex Proxy Switcher"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.codexproxyswitcher"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
)

# 源码统一 UTF-8；MSVC 需要显式声明，否则中文字面量会乱码
if(MSVC)
    target_compile_options(CodexProxySwitcher PRIVATE /utf-8)
elseif(MINGW)
    target_link_options(CodexProxySwitcher PRIVATE -static-libgcc -static-libstdc++)
endif()

if(WIN32)
    # ole32 / shell32：COM 应用激活；advapi32：注册表环境变量；user32：广播 WM_SETTINGCHANGE
    target_link_libraries(CodexProxySwitcher PRIVATE ole32 shell32 advapi32 user32)
    target_compile_definitions(CodexProxySwitcher PRIVATE
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

if(APPLE)
    set_target_properties(CodexProxySwitcher PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/Info.plist.in")
endif()

install(TARGETS CodexProxySwitcher
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib)