/// @file src/ai/opponent.cpp
/// @brief 对局配置的初值、校验、展示和资源准备。

#include "opponent.h"

#include <algorithm>
#include <stdexcept>

#include "ai.h"
#include "ntuple.h"

namespace ai {

PlayerConfig custom_defaults(SearchKind search) {
    for (const auto& preset : kLevelPresets) {
        if (preset.config.search == search) {
            return preset.config;
        }
    }
    return PlayerConfig{search};
}

void validate_opponent(const PlayerConfig& config) {
    if (!is_valid_player_config(config) || config.mcts.playouts > kMaxMctsPlayouts) {
        throw std::invalid_argument("对手的算法或参数不合法");
    }
    const auto control = [](unsigned char ch) { return ch < 0x20 || ch == 0x7f; };
    if ((config.eval != EvalKind::Ntuple && !config.weights_path.empty()) ||
        std::any_of(config.weights_path.begin(), config.weights_path.end(), control)) {
        throw std::invalid_argument("对手的权重路径不合法");
    }
}

bool same_strategy(const PlayerConfig& lhs, const PlayerConfig& rhs) {
    if (lhs.search != rhs.search || lhs.eval != rhs.eval ||
        lhs.endgame_enabled() != rhs.endgame_enabled() || lhs.weights_path != rhs.weights_path) {
        return false;
    }
    switch (lhs.search) {
        case SearchKind::Expectiminimax: {
            const auto& a = lhs.expectiminimax;
            const auto& b = rhs.expectiminimax;
            return a.max_depth == b.max_depth && a.min_depth == b.min_depth &&
                   a.node_budget == b.node_budget && a.time_budget_ms == b.time_budget_ms;
        }
        case SearchKind::Mcts:
            return lhs.mcts.playouts == rhs.mcts.playouts &&
                   lhs.mcts.leaf_search_depth == rhs.mcts.leaf_search_depth &&
                   lhs.mcts.exploration == rhs.mcts.exploration;
        case SearchKind::Graph:
            return lhs.graph.max_nodes == rhs.graph.max_nodes;
        case SearchKind::Random:
        case SearchKind::Greedy:
        case SearchKind::Defense:
            return true;
    }
    return false;
}

std::string opponent_name(const PlayerConfig& config) {
    for (const auto& preset : kLevelPresets) {
        if (same_strategy(config, preset.config)) {
            return std::string(preset.name);
        }
    }
    std::string name = "自定义 · " + player_name(config);
    if (config.search == SearchKind::Expectiminimax) {
        const auto& search = config.expectiminimax;
        if (search.max_depth > 0) {
            name += " " + std::to_string(search.max_depth) + " 层";
        }
        if (search.node_budget > 0) {
            name += " " + std::to_string(search.node_budget) + " 节点";
        }
        if (search.time_budget_ms > 0) {
            name += " " + std::to_string(search.time_budget_ms) + " ms";
        }
    } else if (config.search == SearchKind::Mcts) {
        name += " " + std::to_string(config.mcts.playouts) + " 次";
    } else if (config.search == SearchKind::Graph) {
        name += " " + std::to_string(config.graph.max_nodes) + " 节点";
    }
    return name;
}

void prepare_opponent(const PlayerConfig& config) {
    validate_opponent(config);
    if (config.eval == EvalKind::Ntuple) {
        const auto path = config.weights_path.empty() ? detail::default_ntuple_weights_path()
                                                      : config.weights_path;
        [[maybe_unused]] const auto& weights = detail::cached_ntuple_weights(path);
    }
    if (config.endgame_enabled()) {
        preload_endgame_table();
    }
}

}  // namespace ai
