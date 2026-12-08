#pragma once

#include <QStringList>

// 命令行模式。设计成「无参数即 GUI」，带触发参数即纯命令行执行后退出，
// 方便写进 .bat / 快捷方式 / 定时任务，也方便脚本判断退出码。
namespace Cli {

// 在创建 Q*Application 之前用原始 argv 判断是否走命令行（不带 Qt 依赖）
bool looksLikeCli(int argc, char **argv);

// 返回值 >= 0 表示命令行模式已执行完毕，直接作为进程退出码；
// 返回 -1 表示应当继续走 GUI。
int run(const QStringList &arguments);

} // namespace Cli