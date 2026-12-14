/// @file src/ai/race_eval.cpp
/// @brief 手写竞速评估的实现：竞速分布表与双方胜率。
///
/// 竞速表在首次使用时构建一次（46656 个单方状态），之后只读，评估路径因此没有
/// 额外分配；评估只使用几何距离，不修改传入局面。

#include "race_eval.h"

#include <algorithm>
#include <array>
#include <limits>
#include <vector>

#include "core/board.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"

namespace ai::detail {

namespace {

// 竞速模型：单方 6 个编号，0=被吃，1..5=到目标角的距离+1。
// 46656 = 6^6 个状态；表里存"按最小化期望到达时间走，第 t 回合获胜"的概率。
constexpr int kPieceCount = core::Board::kPiecesPerSide;
constexpr int kRaceMaxStep = 19;
constexpr int kRaceStateCount = 46656;
constexpr std::array<int, 6> kPower6{1, 6, 36, 216, 1296, 7776};
constexpr int kMaxDistance = static_cast<int>(core::Board::kSize) - 1;

using RaceDistribution = std::array<float, kRaceMaxStep + 1>;
using RaceTable = std::vector<RaceDistribution>;

// 双方各自按竞速表编码成下标；只使用几何距离，不看占位。
// 判胜负时两边都要编码，扫一遍棋盘就能同时填两个编码，比各扫一遍省一半。
struct RaceCodes {
    int red = 0;
    int blue = 0;
};

RaceCodes race_codes(const core::GameState& state) {
    std::array<int, kPieceCount> red_digits{};
    std::array<int, kPieceCount> blue_digits{};
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const core::Piece& piece = state.board.at({x, y});
            if (piece.id < 1 || piece.id > kPieceCount) {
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

    RaceCodes codes;
    for (int i = 0; i < kPieceCount; ++i) {
        const std::size_t index = static_cast<std::size_t>(i);
        codes.red += red_digits[index] * kPower6[index];
        codes.blue += blue_digits[index] * kPower6[index];
    }
    return codes;
}

// 打表：每个状态对 6 个点数各选期望最短的棋子，分布后移一回合再平均。
RaceTable build_race_table() {
    RaceTable table(kRaceStateCount);
    std::vector<double> expected_time(kRaceStateCount, 0.0);
    std::array<int, kPieceCount> digits{};
    std::array<double, kRaceMaxStep + 1> tmp{};

    for (int code = 1; code < kRaceStateCount; ++code) {
        for (int i = 0; i < kPieceCount; ++i) {
            digits[static_cast<std::size_t>(i)] = (code / kPower6[static_cast<std::size_t>(i)]) % 6;
        }

        // 任意一枚棋子已经在目标角，这一方已经赢了。
        if (std::find(digits.begin(), digits.end(), 1) != digits.end()) {
            table[static_cast<std::size_t>(code)][0] = 1.0F;
            continue;
        }

        tmp.fill(0.0);
        double total_expected = 0.0;
        for (int dice = 1; dice <= kPieceCount; ++dice) {
            const auto ids = core::rules::selectable_ids_for(
                dice, [&](int id) { return digits[static_cast<std::size_t>(id - 1)] != 0; });

            double best_expected = std::numeric_limits<double>::infinity();
            int best_next = -1;
            for (int id : ids) {
                if (id == -1) {
                    continue;
                }
                const int next = code - kPower6[static_cast<std::size_t>(id - 1)];
                if (expected_time[static_cast<std::size_t>(next)] < best_expected) {
                    best_expected = expected_time[static_cast<std::size_t>(next)];
                    best_next = next;
                }
            }

            // 非零状态至少有一枚棋子，降级选子必然能选到；这里只做防御。
            if (best_next == -1) {
                continue;
            }
            for (int step = 1; step <= kRaceMaxStep; ++step) {
                tmp[static_cast<std::size_t>(step)] +=
                    table[static_cast<std::size_t>(best_next)][static_cast<std::size_t>(step - 1)];
            }
            total_expected += best_expected + 1.0;
        }

        double mass = 0.0;
        for (int step = 1; step <= kRaceMaxStep; ++step) {
            const double value =
                tmp[static_cast<std::size_t>(step)] / static_cast<double>(kPieceCount);
            table[static_cast<std::size_t>(code)][static_cast<std::size_t>(step)] =
                static_cast<float>(value);
            mass += value;
        }
        // 分布在 kRaceMaxStep 处截断，尾部概率没有计入；按行归一化，让 win_rate 得到
        // “在截断范围内结束”的条件概率，而不是一个偏小的累计值。
        if (mass > 0.0) {
            for (int step = 1; step <= kRaceMaxStep; ++step) {
                table[static_cast<std::size_t>(code)][static_cast<std::size_t>(step)] =
                    static_cast<float>(
                        table[static_cast<std::size_t>(code)][static_cast<std::size_t>(step)] /
                        mass);
            }
        }
        expected_time[static_cast<std::size_t>(code)] =
            total_expected / static_cast<double>(kPieceCount);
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

// 双方都按竞速表独立推进时的胜率：P(我方 T <= 对方 T)。
// 当前行棋方先手，所以 t 相同时算我方赢。
double win_rate(const core::GameState& state, core::Side root) {
    if (state.winner != core::Side::None) {
        return state.winner == root ? 1.0 : 0.0;
    }

    const core::Side mover = state.current_side;
    if (mover == core::Side::None) {
        return 0.0;
    }
    const RaceCodes codes = race_codes(state);
    const int mover_state = mover == core::Side::Red ? codes.red : codes.blue;
    const int opponent_state = mover == core::Side::Red ? codes.blue : codes.red;
    const RaceTable& table = race_table();

    double cumulative = 0.0;
    double mover_win = 0.0;
    for (int step = 0; step <= kRaceMaxStep; ++step) {
        cumulative += table[static_cast<std::size_t>(mover_state)][static_cast<std::size_t>(step)];
        mover_win +=
            cumulative *
            table[static_cast<std::size_t>(opponent_state)][static_cast<std::size_t>(step)];
    }
    // 浮点累加的舍入可能轻微越界，夹到 [0,1] 后再转成胜负评估。
    mover_win = std::clamp(mover_win, 0.0, 1.0);
    return mover == root ? mover_win : 1.0 - mover_win;
}

double evaluate(const core::GameState& state, core::Side root) {
    return win_rate(state, root);
}

}  // namespace ai::detail
