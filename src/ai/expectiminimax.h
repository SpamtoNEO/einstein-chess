/// @file src/ai/expectiminimax.h
/// @brief Expectiminimax 搜索接口：固定深度，或按节点/墙钟预算迭代加深。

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

/// @brief 走子节点的 Expectiminimax 值。
/// @param state 当前对局状态
/// @param depth 剩余搜索层数，按 ply 计
/// @param root 评估视角的一方
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @param tt 机会节点置换表；Expectiminimax 生产路径总是传入，MCTS 叶节点修正传空表示
///           本次叶搜索不另建表（不是用户可选项）
/// @param probe 启用四子表时传入当前局面的棋子计数
/// @param cancelled 与外层 MCTS 共用的取消标志
/// @return root 视角的局面值
/// @throws SearchCancelled 检测到取消请求
[[nodiscard]] double search_move_node(const core::GameState& state, int depth, core::Side root,
                                      const NtupleWeights* ntuple = nullptr,
                                      TranspositionTable* tt = nullptr, endgame::Probe probe = {},
                                      const std::atomic_bool* cancelled = nullptr);

/// @brief 掷骰节点的期望值，对 1..kDiceFaceCount 点等概率求平均。
/// @param state 当前对局状态
/// @param depth 剩余搜索层数，按 ply 计
/// @param root 评估视角的一方
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @param tt 机会节点置换表；Expectiminimax 生产路径总是传入，MCTS 叶节点修正传空表示
///           本次叶搜索不另建表（不是用户可选项）
/// @param probe 启用四子表时传入当前局面的棋子计数
/// @return root 视角的局面值
[[nodiscard]] double search_chance_node(const core::GameState& state, int depth, core::Side root,
                                        const NtupleWeights* ntuple = nullptr,
                                        TranspositionTable* tt = nullptr,
                                        endgame::Probe probe = {});

/// @brief 按深度与预算为当前回合方选择一步走法。
/// @param state 当前对局状态
/// @param options 深度与预算。设有预算时可将最大深度置零，算到底或用完预算即停止。
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @param probe 当前盘面的剩余棋子计数，留空时不查四子表
/// @param cache 同一局共用的置换表，留空时只在本次决策内复用结果
/// @param cancelled 本次决策的取消标志，留空时只检查搜索预算
/// @return 选定的着法与本次搜索统计
/// @throws std::invalid_argument 深度配置无效或枚举不到合法着法
/// @throws SearchCancelled 检测到取消请求
[[nodiscard]] SearchOutcome choose_expectiminimax(const core::GameState& state,
                                                  const ExpectiminimaxConfig& options,
                                                  const NtupleWeights* ntuple = nullptr,
                                                  endgame::Probe probe = {},
                                                  TranspositionTable* cache = nullptr,
                                                  const std::atomic_bool* cancelled = nullptr);

/// @brief 固定深度版的便捷入口，等价于只设 `max_depth` 的 `ExpectiminimaxConfig`。
/// @param state 当前对局状态
/// @param max_depth 搜索深度，按 ply 计；小于 1 时按 1 处理
/// @param ntuple 可选的 n-tuple 叶节点评估；为空时用竞速表
/// @return 一步合法走法
/// @throws std::invalid_argument 超过允许指定的深度或枚举不到合法着法
[[nodiscard]] core::Move choose_expectiminimax(const core::GameState& state, int max_depth,
                                               const NtupleWeights* ntuple = nullptr);

}  // namespace ai::detail
