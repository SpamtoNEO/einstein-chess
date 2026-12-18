/// @file src/parse/console_main.cpp
/// @brief 让命令行游戏和离线工具都从入口拿到 UTF-8 参数。

#include "console_main.h"

#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
// 窄字符 main 收到参数前，Windows 可能已经把系统代码页无法表示的字符换成了问号。
int wmain(int argc, wchar_t* argv[]) {
    std::vector<std::string> utf8;
    std::vector<char*> args;
    try {
        for (int i = 0; i < argc; ++i) {
            utf8.push_back(std::filesystem::path(argv[i]).u8string());
        }
        // 字符串全部就位后再取指针，以免向量扩容使之前的地址失效。
        for (auto& arg : utf8) {
            args.push_back(arg.data());
        }
        args.push_back(nullptr);
    } catch (const std::exception& error) {
        std::cerr << "无法读取命令行参数: " << error.what() << '\n';
        return 2;
    }
    return run_console(argc, args.data());
}
#else
int main(int argc, char* argv[]) {
    return run_console(argc, argv);
}
#endif
