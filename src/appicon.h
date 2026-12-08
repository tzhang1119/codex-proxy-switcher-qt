#pragma once

#include <QIcon>

// 运行期绘制图标，避免依赖二进制资源文件，三个平台表现一致。
namespace AppIcon {
QIcon create(int size = 256);
}