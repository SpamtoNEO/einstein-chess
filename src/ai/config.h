/// @file src/ai/config.h
/// @brief AI 的搜索、评估与组合配置。
///
/// 搜索算法与评估函数是两个正交维度：
/// - `SearchKind` 决定走子搜索形态；
/// - `EvalKind` 决定静态评估方法。
///
/// `PlayerConfig` 把两者与各自的参数放在一起，作为 `decide_move()` 的唯一配置入口。
/// 档位预设（`LevelPreset`）只是 `PlayerConfig` 的具名组合，不参与算法分发。

#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace ai {

/// @brief 决策者种类：搜索算法与启发式策略放在同一维度，因为它们都由 `decide_move()` 分发。
///
/// `Random` 同时供界面和实验使用，`Greedy` 与 `Defense` 仅用于对照实验。
enum class SearchKind : std::uint8_t {
    Random,          ///< 均匀随机，作为基线。
    Expectiminimax,  ///< 固定深度或迭代加深的期望搜索。
    Mcts,            ///< 带机会节点的蒙特卡洛树搜索。
    Graph,           ///< 有界可达状态图上的反向归纳。
    Greedy,          ///< 一层静态最优：走完这步后用竞速表打分，不推对手应手。
    Defense,         ///< 一层防守：先判立即胜，再最小化对手六个骰面的威胁面数。
};

/// @brief 静态评估方法，供搜索边界估值或走法排序使用。
enum class EvalKind : std::uint8_t {
    Race,    ///< 手写竞速分布表。
    Ntuple,  ///< 离线训练的 n-tuple 价值网络。
};

/// @brief 全部决策者，供命令行与测试遍历。
inline constexpr std::array kSearchKinds = {SearchKind::Expectiminimax, SearchKind::Mcts,
                                            SearchKind::Graph,          SearchKind::Greedy,
                                            SearchKind::Defense,        SearchKind::Random};

/// @brief 全部评估函数，供命令行与测试遍历。
inline constexpr std::array kEvalKinds = {EvalKind::Race, EvalKind::Ntuple};

/// @brief 判断决策者值是否已定义。
/// @param search 待检查的决策者
/// @return 属于已定义枚举值时返回 true
[[nodiscard]] constexpr bool is_valid_search_kind(SearchKind search) noexcept {
    return search == SearchKind::Random || search == SearchKind::Expectiminimax ||
           search == SearchKind::Mcts || search == SearchKind::Graph ||
           search == SearchKind::Greedy || search == SearchKind::Defense;
}

/// @brief 判断评估值是否已定义。
/// @param eval 待检查的评估函数
/// @return 属于已定义枚举值时返回 true
[[nodiscard]] constexpr bool is_valid_eval_kind(EvalKind eval) noexcept {
    return eval == EvalKind::Race || eval == EvalKind::Ntuple;
}

/// @brief 允许显式指定的最大深度，包括迭代加深的起始深度。
inline constexpr int kMaxSearchDepth = 32;

/// @brief 期望搜索参数。
///
/// 两项预算均为零时只搜 `max_depth`。启用任一预算后从 `min_depth` 逐层加深，
/// 所有分支都算到终局或查到残局表时自动停止。预算耗尽时优先使用最近一次完整结果。
struct ExpectiminimaxConfig {
    /// 按走子手数计，1 只看当前这一步。0 表示不设深度上限，必须另有节点或时间预算。
    int max_depth = 5;
    /// 迭代加深的起始深度。至少为 1，设有深度上限时不能超过上限。
    int min_depth = 1;
    /// 一次决策最多进入的搜索节点数，0 表示不限制节点数。
    long long node_budget = 0;
    /// 搜索时间预算（毫秒），0 表示不限时。界面档位保持不限时以便读档复现。
    /// Botzone 和显式指定时限的匹配赛可能因机器负载不同而选出不同着法。
    long long time_budget_ms = 0;

    [[nodiscard]] constexpr bool has_budget() const noexcept {
        return node_budget > 0 || time_budget_ms > 0;
    }

    /// @brief 没有预算时必须指定固定深度，否则无法确定从哪一层开始。
    [[nodiscard]] constexpr bool valid_depth() const noexcept {
        if (min_depth < 1 || min_depth > kMaxSearchDepth) {
            return false;
        }
        return max_depth == 0 ? has_budget()
                              : min_depth <= max_depth && max_depth <= kMaxSearchDepth;
    }
};

/// @brief 蒙特卡洛树搜索参数。
///
/// 预算按固定模拟次数计算，不读墙钟：同一局面在同一种子下必须给出同一决策。
struct MctsConfig {
    /// 每次决策的模拟次数。树按需增长，内存用量还取决于局面。
    int playouts = 4000;
    /// 模拟达到手数上限仍未分胜负时，期望搜索再看的手数。0 表示直接静态评估。
    int leaf_search_depth = 3;
    /// UCT 探索系数。所有走法都试过后，系数越大越愿意再试访问较少的走法。
    double exploration = 1.5;
};

/// @brief 有界可达状态图搜索参数。
///
/// 从当前局面展开 `max_nodes` 个图节点，未展开的边界用竞速表或 n-tuple 估值；
/// 预算按节点数而不是墙钟，保证同一种子与配置下复现。
struct GraphConfig {
    /// 图节点上限（含根）；达到后新子节点直接按静态评估截断。
    int max_nodes = 50000;
};

/// @brief 配置允许的最大节点预算。
inline constexpr long long kMaxNodeBudget = 1'000'000'000LL;
/// @brief 墙钟预算最多一天，避免把过大的毫秒数加到当前时间上。
inline constexpr long long kMaxTimeBudgetMs = 86'400'000LL;
/// 图搜索实际能展开的节点上限。
inline constexpr int kMaxGraphNodes = 2'000'000;
/// 用于开局和配对比赛的单手模拟次数上限。
inline constexpr int kMaxMctsPlayouts = 1'000'000;
/// 蒙特卡洛树搜索的叶节点最多补搜的手数。
inline constexpr int kMaxLeafSearchDepth = 8;

/// @brief 只有搜索算法会展开后继局面，三个基线策略保持原有选步规则。
[[nodiscard]] constexpr bool supports_endgame(SearchKind search) noexcept {
    return search == SearchKind::Expectiminimax || search == SearchKind::Mcts ||
           search == SearchKind::Graph;
}

/// @brief 一次决策的完整配置：搜索算法、评估函数与各自参数。
///
/// 配置自带权重路径，可直接复制到对局和后台任务。只有 n-tuple 会读取权重，
/// 路径为空时使用默认文件。随机、贪婪和防守只支持竞速评估。
struct PlayerConfig {
    SearchKind search = SearchKind::Expectiminimax;
    EvalKind eval = EvalKind::Race;
    ExpectiminimaxConfig expectiminimax{};
    MctsConfig mcts{};
    std::string weights_path{};
    GraphConfig graph{};
    bool use_endgame_table = true;  ///< 三种搜索默认查四子表，基线策略忽略此项。

    [[nodiscard]] constexpr bool endgame_enabled() const noexcept {
        return use_endgame_table && supports_endgame(search);
    }
};

/// @brief 判断组合是否受支持。
/// @param config 待检查的组合
/// @return 搜索/评估值合法、期望搜索的深度与预算自洽，且基线决策者只与 `Race` 组合时返回 true
[[nodiscard]] constexpr bool is_valid_player_config(const PlayerConfig& config) noexcept {
    if (!is_valid_search_kind(config.search) || !is_valid_eval_kind(config.eval)) {
        return false;
    }
    const ExpectiminimaxConfig& search = config.expectiminimax;
    if (!search.valid_depth()) {
        return false;
    }
    if (search.node_budget < 0 || search.node_budget > kMaxNodeBudget) {
        return false;
    }
    if (search.time_budget_ms < 0 || search.time_budget_ms > kMaxTimeBudgetMs) {
        return false;
    }
    // 拒绝无穷和 NaN，保证 UCT 使用正的有限探索系数。
    if (config.mcts.playouts < 1 || config.mcts.leaf_search_depth < 0 ||
        config.mcts.leaf_search_depth > kMaxLeafSearchDepth || !(config.mcts.exploration > 0.0) ||
        !std::isfinite(config.mcts.exploration)) {
        return false;
    }
    if (config.graph.max_nodes < 1 || config.graph.max_nodes > kMaxGraphNodes) {
        return false;
    }
    const bool baseline = config.search == SearchKind::Random ||
                          config.search == SearchKind::Greedy ||
                          config.search == SearchKind::Defense;
    return !baseline || config.eval == EvalKind::Race;
}

}  // namespace ai
