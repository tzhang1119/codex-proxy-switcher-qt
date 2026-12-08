#include "launcher.h"

#include <QtGlobal>

#if defined(Q_OS_WIN)
PlatformLauncher *createWindowsLauncher();
#elif defined(Q_OS_MACOS)
PlatformLauncher *createMacLauncher();
#elif defined(Q_OS_LINUX)
PlatformLauncher *createLinuxLauncher();
#endif

PlatformLauncher *createPlatformLauncher()
{
#if defined(Q_OS_WIN)
    return createWindowsLauncher();
#elif defined(Q_OS_MACOS)
    return createMacLauncher();
#elif defined(Q_OS_LINUX)
    return createLinuxLauncher();
#else
#error "Unsupported platform: 目前只实现 Windows / macOS / Linux"
#endif
}