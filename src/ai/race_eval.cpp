/// @file src/ai/race_eval.cpp
/// @brief 手写竞速评估的实现：竞速分布表与双方胜率。
///
/// 竞速表在首次使用时构建，之后只读。评估只使用几何距离，不修改传入局面。

#include "race_eval.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <limits>
#include <vector>

#include "core/board.h"
#include "core/dice.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"

namespace ai::detail {

namespace {

// 每枚棋子占一位。0 表示被吃，其余值是到目标角的距离加一。
constexpr int kMaxDistance = static_cast<int>(core::Board::kSize) - 1;
constexpr int kStatesPerPiece = kMaxDistance + 2;
using RaceDigits = std::array<int, core::Board::kPiecesPerSide>;

// 1 号棋子在最低位。棋子向目标靠近一步，局面编码就减去该位的位权。
constexpr RaceDigits make_place_values() {
    RaceDigits places{};
    places[0] = 1;
    for (std::size_t i = 1; i < places.size(); ++i) {
        places[i] = places[i - 1] * kStatesPerPiece;
    }
    return places;
}

constexpr auto kPlaceValues = make_place_values();
constexpr int kRaceStateCount = kPlaceValues.back() * kStatesPerPiece;

// 在竞速模型中每步都让一枚棋子靠近一格。最迟所有棋子都只差一步时，下一步必胜。
constexpr int kRaceMaxStep = core::Board::kPiecesPerSide * (kMaxDistance - 1) + 1;

using RaceDistribution = std::array<double, kRaceMaxStep + 1>;
using RaceTable = std::vector<RaceDistribution>;

// 打表：每个状态对 6 个点数各选期望最短的棋子，分布后移一回合再平均。
RaceTable build_race_table() {
    RaceTable table(kRaceStateCount);
    std::vector<double> expected_time(kRaceStateCount, 0.0);
    RaceDigits digits{};

    for (int code = 1; code < kRaceStateCount; ++code) {
        for (std::size_t i = 0; i < digits.size(); ++i) {
            digits[i] = (code / kPlaceValues[i]) % kStatesPerPiece;
        }

        auto& distribution = table[static_cast<std::size_t>(code)];
        // 任意一枚棋子已经在目标角，这一方已经赢了。
        if (std::find(digits.begin(), digits.end(), 1) != digits.end()) {
            distribution[0] = 1.0;
            continue;
        }

        double total_expected = 0.0;
        for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
            const auto ids = core::rules::selectable_ids_for(
                dice, [&](int id) { return digits[static_cast<std::size_t>(id - 1)] != 0; });

            double best_expected = std::numeric_limits<double>::infinity();
            int best_next = -1;
            for (int id : ids) {
                if (id == -1) {
                    continue;
                }
                const int next = code - kPlaceValues[static_cast<std::size_t>(id - 1)];
                if (expected_time[static_cast<std::size_t>(next)] < best_expected) {
                    best_expected = expected_time[static_cast<std::size_t>(next)];
                    best_next = next;
                }
            }

            // 非零状态至少有一枚棋子，降级选子必然能选到；这里只做防御。
            if (best_next == -1) {
                continue;
            }
            const auto& next_distribution = table[static_cast<std::size_t>(best_next)];
            for (std::size_t step = 1; step < distribution.size(); ++step) {
                distribution[step] += next_distribution[step - 1];
            }
            total_expected += best_expected + 1.0;
        }

        double mass = 0.0;
        for (double& probability : distribution) {
            probability /= core::kDiceFaceCount;
            mass += probability;
        }
        // 完整分布的概率和应为 1，按行归一化以减小累计舍入误差。
        if (mass > 0.0) {
            for (double& probability : distribution) {
                probability /= mass;
            }
        }
        expected_time[static_cast<std::size_t>(code)] = total_expected / core::kDiceFaceCount;
    }
    return table;
}

const RaceTable& race_table() {
    static const RaceTable table = build_race_table();
    return table;
}

}  // namespace

int distance_to_goal(core::Pos pos, core::Side side) {
    if (side == core::Side::Red) {
        return std::max(kMaxDistance - static_cast<int>(pos.x),
                        kMaxDistance - static_cast<int>(pos.y));
    }
    if (side == core::Side::Blue) {
        return std::max(static_cast<int>(pos.x), static_cast<int>(pos.y));
    }
    return kMaxDistance;
}

RaceCodes::RaceCodes(const core::Board& board) {
    RaceDigits red_digits{};
    RaceDigits blue_digits{};
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const core::Piece& piece = board.at({x, y});
            if (piece.id < 1 || piece.id > core::Board::kPiecesPerSide) {
                continue;
            }
            if (piece.side == core::Side::Red) {
                red_digits[static_cast<std::size_t>(piece.id - 1)] =
                    distance_to_goal({x, y}, core::Side::Red) + 1;
            } else if (piece.side == core::Side::Blue) {
                blue_digits[static_cast<std::size_t>(piece.id - 1)] =
                    distance_to_goal({x, y}, core::Side::Blue) + 1;
            }
        }
    }

    for (std::size_t i = 0; i < kPlaceValues.size(); ++i) {
        red_ += red_digits[i] * kPlaceValues[i];
        blue_ += blue_digits[i] * kPlaceValues[i];
    }
}

RaceCodes RaceCodes::after(const core::Board& board, const core::Move& move) const {
    auto next = *this;
    const auto adjust = [&](const core::Piece& piece, int delta) {
        assert(piece.id >= 1 && piece.id <= core::Board::kPiecesPerSide);
        int& code = piece.side == core::Side::Red ? next.red_ : next.blue_;
        code += delta * kPlaceValues[static_cast<std::size_t>(piece.id - 1)];
    };

    const auto& moving = board.at(move.from);
    adjust(moving,
           distance_to_goal(move.to, moving.side) - distance_to_goal(move.from, moving.side));
    const auto& captured = board.at(move.to);
    if (captured.side != core::Side::None) {
        // 被吃的棋子这一位要清零，吃己方棋子时两次更新落在同一个下标上。
        adjust(captured, -(distance_to_goal(move.to, captured.side) + 1));
    }
    return next;
}

// 双方都按竞速表独立推进时的胜率：P(我方 T <= 对方 T)。
// 当前行棋方先手，所以 t 相同时算我方赢。
double RaceCodes::win_rate(const core::GameState& state, core::Side root) const {
    if (state.winner != core::Side::None) {
        return state.winner == root ? 1.0 : 0.0;
    }

    const core::Side mover = state.current_side;
    if (mover == core::Side::None) {
        return 0.0;
    }
    const int mover_state = mover == core::Side::Red ? red_ : blue_;
    const int opponent_state = mover == core::Side::Red ? blue_ : red_;
    const RaceTable& table = race_table();
    const auto& mover_times = table[static_cast<std::size_t>(mover_state)];
    const auto& opponent_times = table[static_cast<std::size_t>(opponent_state)];

    double cumulative = 0.0;
    double mover_win = 0.0;
    for (std::size_t step = 0; step < mover_times.size(); ++step) {
        cumulative += mover_times[step];
        mover_win += cumulative * opponent_times[step];
    }
    // 浮点累加的舍入可能轻微越界，夹到 [0,1] 后再转成胜负评估。
    mover_win = std::clamp(mover_win, 0.0, 1.0);
    return mover == root ? mover_win : 1.0 - mover_win;
}

double win_rate(const core::GameState& state, core::Side root) {
    return RaceCodes(state.board).win_rate(state, root);
}

double evaluate(const core::GameState& state, core::Side root) {
    return win_rate(state, root);
}

}  // namespace ai::detail
