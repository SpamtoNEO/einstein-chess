/// @file src/ai/config.h
/// @brief AI 的搜索、评估与组合配置。
///
/// 搜索算法与评估函数是两个正交维度：
/// - `SearchKind` 决定走子搜索形态；
/// - `EvalKind` 决定叶节点估值来源。
///
/// `PlayerConfig` 把两者与各自的参数放在一起，作为 `decide_move()` 的唯一配置入口。
/// 档位预设（`LevelPreset`）只是 `PlayerConfig` 的具名组合，不参与算法分发。

#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace ai {

/// @brief 决策者种类：搜索算法与启发式策略放在同一维度，因为它们都由 `decide_move()` 分发。
///
/// 搜索类是 `Expectiminimax`、`Mcts`、`Graph`；`Random`、`Greedy`、`Defense` 不做搜索
/// （或只做一层），用于对手池与行为对照，不参与界面档位。枚举值写进存档，只能追加。
enum class SearchKind : std::uint8_t {
    Random,          ///< 均匀随机，作为基线。
    Expectiminimax,  ///< 固定深度 Expectiminimax。
    Mcts,            ///< 带机会节点的蒙特卡洛树搜索。
    Graph,           ///< 有界可达状态图上的反向归纳。
    Greedy,          ///< 一层静态最优：走完这步后用竞速表打分，不推对手应手。
    Defense,         ///< 一层防守：先判立即胜，再最小化对手六个骰面的威胁面数。
};

/// @brief 叶节点估值来源。
enum class EvalKind : std::uint8_t {
    Race,    ///< 手写竞速分布表。
    Ntuple,  ///< 离线训练的 n-tuple 价值网络。
};

/// @brief 全部决策者，供命令行与测试遍历。
inline constexpr std::array kSearchKinds = {SearchKind::Random, SearchKind::Expectiminimax,
                                            SearchKind::Mcts,   SearchKind::Graph,
                                            SearchKind::Greedy, SearchKind::Defense};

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

/// @brief 期望搜索参数。
///
/// 迭代加深由预算字段开启：
/// - `node_budget == 0 && time_budget_ms == 0`：**固定深度**，只搜 `max_depth` 层；
/// - 否则：**迭代加深**，从 `min_depth` 起逐层加深，任一预算耗尽就退回上一层的结果。
///
/// 节点预算是确定性的：只累计进入搜索的节点数，不读墙钟，因此同一局面在同一种子、同一预算下
/// 总是给出同一决策。墙钟预算则相反，它只用于"上限内尽量深"的场合（Botzone 适配层），
/// 不承诺复现。
struct SearchConfig {
    /// 固定深度模式下的搜索深度，按 ply（走子手数）计：1 只看当前这一步。
    /// 默认 5；`ai_benchmark` 显式使用深度 4，以保持性能基准口径。
    int max_depth = 5;
    /// 迭代加深的起始深度；预算足够时一定会搜满这一层。至少为 1，且不超过 `max_depth`。
    int min_depth = 1;
    /// 一次决策的节点预算（进入搜索的节点数）；<=0 表示不限，按固定深度搜。
    /// 这是复现性依赖的预算口径：预算越大，同一局面下搜得越深。
    long long node_budget = 0;
    /// 一次决策的墙钟预算（毫秒）；<=0 表示不设上限。
    ///
    /// 只有 Botzone 适配层会设它：平台给出硬时限，宁可少搜一层也不能判超时。产品侧
    /// （界面档位、测试、匹配工具）必须保持 0，否则同一局面会因机器负载给出不同着法。
    long long time_budget_ms = 0;
};

/// @brief 蒙特卡洛树搜索参数。
///
/// 预算按固定模拟次数计算，不读墙钟：同一局面在同一种子下必须给出同一决策。
struct MctsConfig {
    /// 每次决策执行的模拟次数；默认 4000 是**基准口径**（匹配赛与文档数字都以它为准）。
    /// 基准口径不是最优值：扫描表明 4000→20000 没有提高胜率（`docs/EXPERIMENTS.md` §5），
    /// 所以没有理由改动它。界面档位另取 1500（参考机约 80 ms），见 `kLevelPresets`。
    /// 预算上限由调用方负责：没有硬上限，极大值会按 `playouts` 预留节点池。
    int playouts = 4000;
    /// 叶节点的 Expectiminimax 修正深度；至少为 1。
    int leaf_search_depth = 3;
    /// PUCT 的探索系数，越大越偏向未访问的着法。
    double exploration = 1.5;
};

/// @brief 有界可达状态图搜索参数。
///
/// 从当前局面展开 `max_nodes` 个图节点，未展开的边界用竞速表或 n-tuple 估值；
/// 预算按节点数而不是墙钟，保证同一种子与配置下复现。
struct GraphConfig {
    /// 图节点上限（含根）；达到后新子节点直接按静态评估截断。
    /// 默认 50000 是**基准口径**（`docs/EXPERIMENTS.md` §3.4 的 43.00% 就是在它上面测的）。
    /// 基准口径不是最优值：50k 与 200k 的胜率相同，加预算不提高棋力；
    /// 界面档位另取 20000（参考机约 60 ms），见 `kLevelPresets`。
    int max_nodes = 50000;
};

/// @brief 参数上限：depth 再高也没有收益，且能挡住 6^depth 的乘法溢出。
inline constexpr int kMaxSearchDepth = 32;
/// @brief 节点预算上限：10 亿节点在本项目的局面规模下相当于"不限"，同时挡住计数溢出。
inline constexpr long long kMaxNodeBudget = 1'000'000'000LL;
/// @brief 墙钟预算上限：一天。够用，且离 time_point 的表示范围还有极大余量。
inline constexpr long long kMaxTimeBudgetMs = 86'400'000LL;

/// @brief 一次决策的完整配置：搜索算法、评估函数与各自参数。
///
/// `weights_path` 为空时使用 `default_ntuple_weights_path()`；只有 `eval == Ntuple`
/// 时才会读取权重。`weights_path` 不拥有内存，调用方保证它在 `decide_move` 返回前有效；
/// 预设表不得填写指向临时字符串的路径。基线决策者（`Random`、`Greedy`、`Defense`）只能与 `Race`
/// 组合。
struct PlayerConfig {
    SearchKind search = SearchKind::Expectiminimax;
    EvalKind eval = EvalKind::Race;
    SearchConfig expectiminimax{};
    MctsConfig mcts{};
    std::string_view weights_path;
    GraphConfig graph{};
};

/// @brief 判断组合是否受支持。
/// @param config 待检查的组合
/// @return 搜索/评估值合法、期望搜索的深度与预算自洽，且基线决策者只与 `Race` 组合时返回 true
[[nodiscard]] constexpr bool is_valid_player_config(const PlayerConfig& config) noexcept {
    if (!is_valid_search_kind(config.search) || !is_valid_eval_kind(config.eval)) {
        return false;
    }
    const SearchConfig& search = config.expectiminimax;
    if (search.max_depth < 1 || search.min_depth < 1 || search.min_depth > search.max_depth) {
        return false;
    }
    // 加上限：深度再高也没有收益，而且能挡住乘法与时间换算的溢出（深度按 6^d 增长）。
    if (search.max_depth > kMaxSearchDepth) {
        return false;
    }
    if (search.node_budget < 0 || search.node_budget > kMaxNodeBudget) {
        return false;
    }
    // 时间预算上限取一天：再大的值没有意义，也能避免 steady_clock 加法的溢出。
    if (search.time_budget_ms < 0 || search.time_budget_ms > kMaxTimeBudgetMs) {
        return false;
    }
    // MCTS 与 Graph 的参数同样要校验：playouts 为 0 没有意义，叶搜索深度落在 0~8，
    // 探索系数必须是正有限数（0 会让 PUCT 退化成只贪当前胜率），图节点数至少为 1。
    if (config.mcts.playouts < 1 || config.mcts.leaf_search_depth < 0 ||
        config.mcts.leaf_search_depth > 8 || !(config.mcts.exploration > 0.0) ||
        !std::isfinite(config.mcts.exploration)) {
        return false;
    }
    if (config.graph.max_nodes < 1) {
        return false;
    }
    const bool baseline = config.search == SearchKind::Random ||
                          config.search == SearchKind::Greedy ||
                          config.search == SearchKind::Defense;
    return !baseline || config.eval == EvalKind::Race;
}

}  // namespace ai
