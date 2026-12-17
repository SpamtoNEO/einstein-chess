/// @file src/ai/opponent.cpp
/// @brief 解析对手预设，检查自定义参数与外部数据。

#include "opponent.h"

#include <stdexcept>
#include <utility>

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

Opponent::Opponent(PlayerConfig config) : choice_(std::move(config)) {
    const auto& settings = std::get<PlayerConfig>(choice_);
    if (!is_valid_player_config(settings) || settings.mcts.playouts > kMaxMctsPlayouts) {
        throw std::invalid_argument("自定义对手的算法或参数不合法");
    }
    if ((settings.eval != EvalKind::Ntuple && !settings.weights_path.empty()) ||
        settings.weights_path.find_first_of("\r\n\0", 0, 3) != std::string::npos) {
        throw std::invalid_argument("自定义对手的权重路径不合法");
    }
}

std::optional<Level> Opponent::level() const {
    if (const auto* preset = std::get_if<Level>(&choice_)) {
        return *preset;
    }
    return std::nullopt;
}

const PlayerConfig& Opponent::config() const& {
    if (const auto preset = level()) {
        if (const auto* settings = level_preset(*preset)) {
            return *settings;
        }
        throw std::invalid_argument("未知的 AI 档位");
    }
    return std::get<PlayerConfig>(choice_);
}

std::string Opponent::name() const {
    if (const auto preset = level()) {
        return level_name(*preset);
    }
    const auto& settings = config();
    std::string name = "自定义 · " + player_name(settings);
    if (settings.search == SearchKind::Expectiminimax) {
        const auto& search = settings.expectiminimax;
        if (search.max_depth > 0) {
            name += " " + std::to_string(search.max_depth) + " 层";
        }
        if (search.node_budget > 0) {
            name += " " + std::to_string(search.node_budget) + " 节点";
        }
        if (search.time_budget_ms > 0) {
            name += " " + std::to_string(search.time_budget_ms) + " ms";
        }
    } else if (settings.search == SearchKind::Mcts) {
        name += " " + std::to_string(settings.mcts.playouts) + " 次";
    } else if (settings.search == SearchKind::Graph) {
        name += " " + std::to_string(settings.graph.max_nodes) + " 节点";
    }
    return name;
}

void Opponent::prepare() const {
    const auto& settings = config();
    if (settings.eval == EvalKind::Ntuple) {
        const auto path = settings.weights_path.empty() ? detail::default_ntuple_weights_path()
                                                        : settings.weights_path;
        [[maybe_unused]] const auto& weights = detail::cached_ntuple_weights(path);
    }
    if (settings.endgame_enabled()) {
        preload_endgame_table();
    }
}

}  // namespace ai
