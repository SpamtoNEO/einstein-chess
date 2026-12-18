/// @file src/parse/console_main.h
/// @brief 命令行程序与平台入口之间的约定。

#pragma once

/// @brief 各程序分别实现此函数。参数按 UTF-8 读取，返回值作为进程退出码。
int run_console(int argc, char* argv[]);
