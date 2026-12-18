/// @file src/ui/cli/opponent_menu.cpp
/// @brief 人机对局的算法菜单。仅询问当前算法生效的参数。

#include "opponent_menu.h"

#include <charconv>
#include <cmath>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "ai/ai.h"
#include "ai/opponent.h"
#include "menu_input.h"
#include "parse/integer.h"

namespace cli {

namespace {

// 回车沿用当前值。输入 back 或读到 EOF 就逐层退出本次配置。
template <typename T>
bool ask_integer(std::string_view label, T& value, long long low, long long high) {
    for (;;) {
        std::cout << label << " [" << value << "]：";
        std::string line;
        if (!std::getline(std::cin, line) || line == "back") {
            return false;
        }
        if (line.empty()) {
            return true;
        }
        const auto number = parse::uint32(line);
        if (number && *number >= low && *number <= high) {
            value = static_cast<T>(*number);
            return true;
        }
        std::cout << "请输入 " << low << " 到 " << high << " 之间的整数。\n";
    }
}

bool ask_exploration(double& value) {
    for (;;) {
        std::cout << "探索系数 [" << value << "]：";
        std::string line;
        if (!std::getline(std::cin, line) || line == "back") {
            return false;
        }
        if (line.empty()) {
            return true;
        }
        double number{};
        const auto* end = line.data() + line.size();
        const auto result = std::from_chars(line.data(), end, number);
        if (result.ec == std::errc{} && result.ptr == end && std::isfinite(number) && number > 0) {
            value = number;
            return true;
        }
        std::cout << "探索系数须为大于 0 的有限数。\n";
    }
}

bool ask_search(ai::ExpectiminimaxConfig& search) {
    if (!ask_integer("节点预算（0 不限）", search.node_budget, 0, ai::kMaxNodeBudget) ||
        !ask_integer("每步限时（毫秒，0 不限）", search.time_budget_ms, 0, ai::kMaxTimeBudgetMs)) {
        return false;
    }
    if (search.time_budget_ms > 0) {
        std::cout
            << "限时搜索受机器负载影响，读档后电脑可能走出不同的一步。实际等待可能超过时限。\n";
        int choice = 2;
        if (!ask_integer("启用限时？1. 启用  2. 取消限时", choice, 1, 2)) {
            return false;
        }
        if (choice == 2) {
            search.time_budget_ms = 0;
            std::cout << "已取消限时。\n";
        }
    }
    if (!search.has_budget()) {
        return ask_integer("固定深度", search.max_depth, 1, ai::kMaxSearchDepth);
    }
    if (!ask_integer("最大深度（0 不限）", search.max_depth, 0, ai::kMaxSearchDepth)) {
        return false;
    }
    const int limit = search.max_depth == 0 ? ai::kMaxSearchDepth : search.max_depth;
    return ask_integer("起始深度", search.min_depth, 1, limit);
}

std::optional<ai::PlayerConfig> customize() {
    std::cout << "【自定义对手】回车沿用方括号内的值，输入 back 返回对手列表。\n";
    for (std::size_t i = 0; i < ai::kSearchKinds.size(); ++i) {
        std::cout << i + 1 << ". " << ai::player_name(ai::custom_defaults(ai::kSearchKinds[i]))
                  << '\n';
    }
    int algorithm = 1;
    if (!ask_integer("搜索算法", algorithm, 1, ai::kSearchKinds.size())) {
        return std::nullopt;
    }
    auto config = ai::custom_defaults(ai::kSearchKinds[static_cast<std::size_t>(algorithm - 1)]);
    if (ai::supports_endgame(config.search)) {
        int eval = 1;
        if (!ask_integer("评估方法  1. 竞速表  2. n-tuple", eval, 1, 2)) {
            return std::nullopt;
        }
        if (eval == 2) {
            config.eval = ai::EvalKind::Ntuple;
            std::cout << "权重文件 [留空使用默认文件]：";
            std::string path;
            if (!std::getline(std::cin, path) || path == "back") {
                return std::nullopt;
            }
            if (!path.empty()) {
                config.weights_path =
                    std::filesystem::absolute(std::filesystem::u8path(path)).u8string();
            }
        }
        int table = config.use_endgame_table ? 1 : 0;
        if (!ask_integer("四子残局表  1. 使用  0. 关闭", table, 0, 1)) {
            return std::nullopt;
        }
        config.use_endgame_table = table == 1;
    }

    if (config.search == ai::SearchKind::Expectiminimax) {
        if (!ask_search(config.expectiminimax)) {
            return std::nullopt;
        }
    } else if (config.search == ai::SearchKind::Mcts) {
        if (!ask_integer("模拟次数", config.mcts.playouts, 1, ai::kMaxMctsPlayouts) ||
            !ask_exploration(config.mcts.exploration) ||
            !ask_integer("叶节点补搜深度（0 直接估分）", config.mcts.leaf_search_depth, 0,
                         ai::kMaxLeafSearchDepth)) {
            return std::nullopt;
        }
    } else if (config.search == ai::SearchKind::Graph) {
        if (!ask_integer("图节点上限", config.graph.max_nodes, 1, ai::kMaxGraphNodes)) {
            return std::nullopt;
        }
    }
    return config;
}

}  // namespace

std::optional<ai::PlayerConfig> choose_opponent() {
    const auto custom = static_cast<int>(ai::kLevelPresets.size()) + 1;
    while (std::cin) {
        auto opponent = ai::level_preset();
        std::cout << "请选择电脑对手:\n";
        for (std::size_t i = 0; i < ai::kLevelPresets.size(); ++i) {
            const auto& preset = ai::kLevelPresets[i];
            std::cout << i + 1 << ". " << preset.name << "  " << preset.description() << '\n';
        }
        std::cout << custom << ". 自定义\n请输入编号 (直接回车默认 " << ai::opponent_name(opponent)
                  << "): ";
        std::string line;
        if (!std::getline(std::cin, line)) {
            break;
        }
        try {
            if (!line.empty()) {
                const auto index = menu_number(line, custom);
                if (!index) {
                    std::cout << "命令不合法\n\n";
                    continue;
                }
                if (*index == custom) {
                    auto choice = customize();
                    if (!choice) {
                        continue;
                    }
                    opponent = std::move(*choice);
                } else {
                    opponent = ai::kLevelPresets[static_cast<std::size_t>(*index - 1)].config;
                }
            }
            ai::prepare_opponent(opponent);
            return opponent;
        } catch (const std::exception& e) {
            std::cout << "无法使用该对手: " << e.what() << "\n\n";
        }
    }
    return std::nullopt;
}

}  // namespace cli
