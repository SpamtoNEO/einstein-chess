/// @file src/ui/botzone/main_botzone.cpp
/// @brief Botzone 适配入口：读一行 JSON、调用协议层、写一行 JSON。
///
/// 每次进程启动只处理一帧，对局历史由平台保存，本程序不持有跨请求状态；
/// 协议解析与响应组装都在 botzone_protocol 库里，本文件只负责 stdin/stdout
/// 与异常兜底。

#include <cstddef>
#include <exception>
#include <iostream>
#include <string>

#include "botzone_protocol.h"

namespace {

/// 单帧输入的字节上限：正常对局历史不到 100 条，1 MiB 已远超实际用量。
/// 超长输入直接当作协议错误，避免一次性读进内存把进程拖死。
constexpr std::size_t kMaxInputBytes = 1024 * 1024;

/// @brief 读一行输入，最多 kMaxInputBytes 字节。
/// @param line 读到的内容（不含换行）
/// @param overflow 是否因为超长而截断
/// @return 是否读到内容；EOF 且无内容时为 false
bool read_line(std::string& line, bool& overflow) {
    line.clear();
    overflow = false;
    int ch = 0;
    while ((ch = std::cin.get()) != EOF) {
        if (ch == '\n') {
            return true;
        }
        if (line.size() < kMaxInputBytes) {
            line.push_back(static_cast<char>(ch));
        } else {
            overflow = true;
        }
    }
    return !line.empty() || overflow;
}

}  // namespace

int main() {
    // 平台每次调用通过 stdin 给一行 JSON；读不到（EOF）就安静退出。
    std::string input_line;
    bool overflow = false;
    if (!read_line(input_line, overflow)) {
        return 0;
    }
    if (overflow) {
        // 超长帧不解析：已经读到的部分可能不是合法 JSON，回空 response 让平台判负，
        // 总比进程被内存拖死更好排查。
        std::cerr << "Botzone 协议错误：输入超过 " << kMaxInputBytes << " 字节" << std::endl;
        std::cout << botzone::empty_response().dump() << std::endl;
        return 0;
    }

    try {
        // 一行紧凑 JSON + 换行，构成完整的一帧响应。
        std::cout << botzone::handle_line(input_line).dump() << std::endl;
    } catch (const botzone::ProtocolError& e) {
        // 平台数据不符合协议：这是外部输入问题，值得单独标出来排查。
        // Botzone 没有定义错误响应，仍回空 response，避免伪造着法。
        std::cerr << "Botzone 协议错误：" << e.what() << std::endl;
        std::cout << botzone::empty_response().dump() << std::endl;
    } catch (const std::exception& e) {
        // 内部错误（例如 AI 无路可走）：同样回空 response，但日志区分开。
        std::cerr << "Botzone 内部错误：" << e.what() << std::endl;
        std::cout << botzone::empty_response().dump() << std::endl;
    }

    return 0;
}
