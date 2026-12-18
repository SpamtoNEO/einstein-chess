/// @file src/ui/botzone/main_botzone.cpp
/// @brief 在首回合加载四子表，按 Botzone 长时运行协议逐帧收发消息。

#include <algorithm>
#include <chrono>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#include "ai/ai.h"
#include "botzone_protocol.h"

namespace {

// 平台在回合间保持输入流打开，读到换行就必须开始决策。
bool read_line(std::string& line) {
    line.clear();
    char ch;
    while (std::cin.get(ch)) {
        if (ch == '\n') {
            return true;
        }
        // 只跳过 CRLF 中的 CR，正文里的单独回车仍占用一个字节。
        if (ch == '\r' && std::cin.peek() == '\n') {
            continue;
        }
        if (line.size() >= botzone::kMaxFrameBytes) {
            throw botzone::ProtocolError("输入超过 " + std::to_string(botzone::kMaxFrameBytes) +
                                         " 字节");
        }
        line.push_back(ch);
    }
    return !line.empty();
}

ai::PlayerConfig first_frame_config(std::optional<ai::SearchCache>& cache) {
    const auto start = std::chrono::steady_clock::now();
    try {
        ai::preload_endgame_table();
    } catch (const std::runtime_error& e) {
        throw botzone::ProtocolError(e.what());
    }

    // 首回合通常只布阵。若进程中途重启，读表、分配置换表和走子共用这一手的预算。
    cache.emplace();
    auto config = ai::kBotzoneConfig;
    const auto elapsed = std::chrono::steady_clock::now() - start;
    const auto load_ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
    auto& budget = config.expectiminimax.time_budget_ms;
    // 搜索把 0 解释为不限时。
    budget = std::max(1LL, budget - load_ms.count());
    return config;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    try {
        std::string line;
        std::optional<ai::SearchCache> cache;
        while (read_line(line)) {
            const auto config = cache ? ai::kBotzoneConfig : first_frame_config(cache);
            const auto reply = botzone::handle_line(line, config, &cache.value());
            // 平台收到标志才结束本回合，必须在等待下一行之前刷新输出。
            std::cout << reply.dump() << '\n'
                      << ">>>BOTZONE_REQUEST_KEEP_RUNNING<<<\n"
                      << std::flush;
        }
        return 0;
    } catch (const botzone::ProtocolError& e) {
        std::cerr << "Botzone 协议错误：" << e.what() << '\n';
    } catch (const std::exception& e) {
        std::cerr << "Botzone 内部错误：" << e.what() << '\n';
    }
    std::cout << botzone::empty_response().dump() << std::endl;
    return 0;
}
