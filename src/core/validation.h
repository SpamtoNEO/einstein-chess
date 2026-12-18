/// @file src/core/validation.h
/// @brief 局面状态的一致性校验。

#pragma once

#include <string>
#include <vector>

#include "game_state.h"

namespace core {

/// @brief 一条局面状态问题，供存档错误提示与测试断言使用。
struct StateIssue {
    std::string field;    ///< 出问题的字段名，例如 current_side
    std::string message;  ///< 面向用户的中文原因
};

/// @brief 校验 GameState 的字段值域与阶段状态机是否自洽。
///
/// 只检查当前快照，不回推整盘棋的走法，也不修改 state。
/// 主要约束：
/// - player1_side 必须是红/蓝；winner 只在 GameOver 阶段可为红/蓝；
/// - LayOut 没有 current_side，已就绪一方必须布满本方起始区，双方不能同时就绪；
/// - 布阵结束后双方必须就绪。掷骰与思考阶段双方都有棋子，当前方为红方或蓝方；
/// - 骰子只在思考阶段存在，且必须是 1..kDiceFaceCount；
/// - 空格编号为 0，棋子编号在合法范围内且同方不重复；
/// - GameOver 的 winner 必须与棋盘一致，掷骰和思考阶段双方都不能已占目标角。
///
/// @return 所有发现的问题；空 vector 表示状态自洽。
[[nodiscard]] std::vector<StateIssue> validate_state(const GameState& state);

/// @brief 校验局面；有任何问题时抛 std::invalid_argument。
/// @throws std::invalid_argument what() 逐条列出字段名与中文原因，可直接展示
void require_valid_state(const GameState& state);

}  // namespace core
