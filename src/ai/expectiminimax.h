/// @file src/ai/expectiminimax.h
/// @brief 固定深度或按节点、时间预算迭代加深的期望搜索。
///
/// 深度按落子手数计算，掷骰不占深度。未提供 ntuple 时使用竞速表。
/// probe 跟踪剩余棋子数，默认关闭四子表。启用后，查表失败会抛出 std::runtime_error。

#pragma once

#include <atomic>
#include <cstddef>

#include "config.h"
#include "core/game_state.h"
#include "core/types.h"
#include "endgame.h"

namespace ai::detail {

class NtupleWeights;
class TranspositionTable;

/// @brief 一次决策的搜索统计。只读输出，不参与决策。
struct SearchStats {
    long long nodes = 0;            ///< 实际进入搜索的节点数（预算按这个口径计）
    long long chance_nodes = 0;     ///< 其中的机会节点数，单独暴露供诊断
    int depth_reached = 0;          ///< 完整搜完的最深层数。唯一着法或首层未完成时为 0
    std::size_t tt_full_skips = 0;  ///< 置换表为保留本轮更深的结果而放弃写入的次数
    bool time_aborted = false;      ///< 本次决策是否被墙钟预算截断
    bool solved = false;            ///< 最近完整一轮的所有分支均已到终局或查到残局表
};

/// @brief 一次决策的结果：着法 + 统计。
struct SearchOutcome {
    core::Move move{};    ///< 选定的着法
    SearchStats stats{};  ///< 搜索统计
};

/// @brief 返回走子节点在 root 一方视角下的分数。轮到 root 取最大值，对手取最小值。
/// @param tt 借用机会节点置换表。MCTS 补搜时传空，不另建表。
/// @throws SearchCancelled 检测到外层搜索的取消请求。
[[nodiscard]] double search_move_node(const core::GameState& state, int depth, core::Side root,
                                      const NtupleWeights* ntuple = nullptr,
                                      TranspositionTable* tt = nullptr, endgame::Probe probe = {},
                                      const std::atomic_bool* cancelled = nullptr);

/// @brief 返回掷骰前的局面分数。每个骰面先选最优走法，再按骰面等权平均。
/// @note 视角与置换表用法同 search_move_node。
[[nodiscard]] double search_chance_node(const core::GameState& state, int depth, core::Side root,
                                        const NtupleWeights* ntuple = nullptr,
                                        TranspositionTable* tt = nullptr,
                                        endgame::Probe probe = {});

/// @brief 为当前行棋方选步，返回走法与本次搜索统计。
/// @pre state 是已校验的思考阶段局面。
/// @param options 有预算时最大深度可为零，算到底或用完预算即停止。
/// @param cache 可借用同一局的置换表，留空时只在本次决策内复用结果。
/// @param cancelled 调用方的取消标志，留空时只检查预算。
/// @throws std::invalid_argument 深度配置无效或没有合法走法。
/// @throws SearchCancelled 检测到取消请求。
[[nodiscard]] SearchOutcome choose_expectiminimax(const core::GameState& state,
                                                  const ExpectiminimaxConfig& options,
                                                  const NtupleWeights* ntuple = nullptr,
                                                  endgame::Probe probe = {},
                                                  TranspositionTable* cache = nullptr,
                                                  const std::atomic_bool* cancelled = nullptr);

/// @brief 固定深度选步，max_depth 小于 1 时按 1 处理。
/// @throws std::invalid_argument 指定深度超过上限或没有合法走法。
[[nodiscard]] core::Move choose_expectiminimax(const core::GameState& state, int max_depth,
                                               const NtupleWeights* ntuple = nullptr);

}  // namespace ai::detail
