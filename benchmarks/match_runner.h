/// @file benchmarks/match_runner.h
/// @brief 两方 AI 的配对自对弈执行器：固定种子、交换红蓝、记录每局结果与单步耗时。
///
/// 职责：只跑一批对局并记录结果，不打印、不做统计推断、不读写存档。
/// 对局推进：复用 core::Game 的布阵、掷骰、走子结算与阶段校验，不复制状态机。
/// 线程：内部调用 ai::set_random_seed，使用进程级全局随机源，同一进程内不能并发调用。
/// 默认：期望搜索（竞速表）对期望搜索（竞速表）、200 局、8
/// 个内置布阵、配对并交换红蓝、每局重新播种。
///
/// 布阵按“玩家”绑定而不是按颜色：`layouts_a` 始终提交给 A 方，`layouts_b` 始终提交给
/// B 方，A 方换边不影响各自使用哪套布阵。配对模式下同组两局共用一套 (A, B) 布阵。
///
/// 前置：布阵必须是 1~6 的排列；run_match 在开赛前统一校验。

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ai/ai.h"
#include "core/board.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"

namespace benchmark {

/// @brief 一方的布阵：下标对应初始格，值是该格的棋子编号。
using Layout = std::array<int, core::Board::kChessCount>;

/// @brief 一批对局使用的布阵集合，按配对组轮换。
using Layouts = std::vector<Layout>;

/// @brief 默认总对局数；偶数才满足配对协议。
inline constexpr int kDefaultGames = 200;

/// @brief 默认基准种子；骰子与 AI 随机源共用这个值。
inline constexpr std::uint32_t kDefaultSeed = 2026;

/// @brief 默认单局手数上限。
inline constexpr int kDefaultMaxPlies = 160;

/// @brief 默认内置布阵集合：每项都是 1~6 的排列，覆盖对称、逆序与交错排列。
inline constexpr std::array<Layout, 8> kDefaultLayouts{{
    {1, 2, 3, 4, 5, 6},
    {6, 5, 4, 3, 2, 1},
    {1, 3, 5, 2, 4, 6},
    {6, 4, 2, 5, 3, 1},
    {2, 1, 4, 3, 6, 5},
    {5, 6, 3, 4, 1, 2},
    {1, 4, 2, 5, 3, 6},
    {6, 3, 5, 2, 4, 1},
}};

/// @brief AI 随机源的播种粒度。
enum class SeedPolicy {
    Once,     ///< 整批只播种一次，随机流从批次开始连续推进。
    PerGame,  ///< 每局用本组种子重新播种，同组两局从同一随机状态开始。
};

/// @brief 一局对局的结果与复现信息。
struct GameRecord {
    int index = 0;                ///< 批次内局号，从 0 开始
    int group = 0;                ///< 配对组号；未配对时等于局号
    std::uint32_t ai_seed = 0;    ///< 本局生效的 AI 随机种子
    std::uint32_t dice_seed = 0;  ///< 本局骰子随机源的种子
    /// 布阵在各自集合中的下标；从指定局面开局（starts 非空）时没有布阵来源，两者为空。
    std::optional<std::size_t> layout_a_index;
    std::optional<std::size_t> layout_b_index;
    core::Side a_side = core::Side::None;  ///< A 方本局阵营
    core::Side winner = core::Side::None;  ///< 胜者；和棋或异常为 None
    int plies = 0;                         ///< 实际走子手数
    bool aborted = false;                  ///< 异常中断；error 说明原因
    bool hit_ply_limit = false;            ///< 达到 max_plies 仍未终局
    std::string error;                     ///< 异常原因；正常为空
    std::vector<double> move_ms;           ///< 每手 AI 决策耗时（毫秒），按手序排列
};

/// @brief 一批对局的配置；默认值与 einstein_match 命令行保持一致。
struct MatchConfig {
    ai::PlayerConfig a;                      ///< A 方搜索 + 评估组合
    ai::PlayerConfig b;                      ///< B 方搜索 + 评估组合
    int games = kDefaultGames;               ///< 总局数；paired 为 true 时必须是偶数
    std::uint32_t ai_seed = kDefaultSeed;    ///< AI 随机源的基准种子
    std::uint32_t dice_seed = kDefaultSeed;  ///< 骰子随机源的基准种子
    Layouts layouts_a{kDefaultLayouts.begin(), kDefaultLayouts.end()};  ///< A 方布阵
    Layouts layouts_b{kDefaultLayouts.begin(), kDefaultLayouts.end()};  ///< B 方布阵
    /// 非空时从这些局面直接开局：第 group 组用 `starts[group % starts.size()]`，
    /// 此时布阵来源不生效（局面里已有棋盘）。每局仍然按 group 播种。
    std::vector<core::GameState> starts;
    int max_plies = kDefaultMaxPlies;              ///< 单局手数上限；达到上限记为和棋
    bool paired = true;                            ///< true 时同组两局共用种子与布阵并交换红蓝
    SeedPolicy seed_policy = SeedPolicy::PerGame;  ///< AI 随机源播种粒度
};

/// @brief 一批对局的汇总；games 保留逐局记录供调用方导出。
struct MatchResult {
    int a_wins = 0;                 ///< A 方胜局
    int b_wins = 0;                 ///< B 方胜局
    int draws = 0;                  ///< 和棋（含达到手数上限）
    int errors = 0;                 ///< 异常中断局数
    int total_plies = 0;            ///< 全部对局的走子手数之和
    double elapsed_ms = 0.0;        ///< 批次墙钟耗时，单位毫秒
    std::vector<GameRecord> games;  ///< 逐局记录，顺序与比赛顺序一致
};

/// @brief 校验布局是否是 1~6 的排列。
/// @note 直接复用 Board::setup_custom 的校验规则，避免在基准工具里复制一份。
[[nodiscard]] inline bool is_valid_layout(const Layout& layout) noexcept {
    try {
        core::Board board;
        board.setup_custom(core::Side::Red, layout);
    } catch (const std::invalid_argument&) {
        return false;
    }
    return true;
}

/// @brief 阵营的稳定英文标记，供 CSV 与日志使用。
[[nodiscard]] inline std::string_view side_token(core::Side side) noexcept {
    switch (side) {
        case core::Side::Red:
            return "red";
        case core::Side::Blue:
            return "blue";
        case core::Side::None:
            return "none";
    }
    return "none";
}

/// @brief 某一方在本组使用的布阵。
/// @param layouts 该方的布阵集合；调用方保证非空
/// @param group 配对组号
/// @return 该组对应的布阵，下标为 group % layouts.size()
[[nodiscard]] inline std::pair<const Layout&, std::size_t> pick_layout(const Layouts& layouts,
                                                                       int group) {
    const std::size_t index = static_cast<std::size_t>(group) % layouts.size();
    return {layouts[index], index};
}

/// @brief 按配置跑完一批对局。
/// @param config 批次配置
/// @return 汇总与逐局记录
/// @throws std::invalid_argument 局数或手数上限非正、搜索/评估组合非法、布阵为空或不是排列，
///         以及 paired 为 true 时局数为奇数
/// @note 调用方负责打印与统计推断；本函数不写文件、不读存档。
[[nodiscard]] inline MatchResult run_match(const MatchConfig& config) {
    if (config.games <= 0) {
        throw std::invalid_argument("对局数必须大于 0");
    }
    if (config.max_plies <= 0) {
        throw std::invalid_argument("单局手数上限必须大于 0");
    }
    if (!ai::is_valid_player_config(config.a) || !ai::is_valid_player_config(config.b)) {
        throw std::invalid_argument("AI 搜索/评估组合非法");
    }
    if (config.starts.empty()) {
        if (config.layouts_a.empty() || config.layouts_b.empty()) {
            throw std::invalid_argument("双方各需要至少一个布阵");
        }
    } else {
        for (const core::GameState& start : config.starts) {
            if (start.phase != core::Phase::Player1Thinking &&
                start.phase != core::Phase::Player2Thinking) {
                throw std::invalid_argument("起始局面必须处于走子阶段");
            }
            if (!start.current_dice.has_value()) {
                throw std::invalid_argument("起始局面必须带骰点");
            }
        }
    }
    if (config.paired && config.games % 2 != 0) {
        throw std::invalid_argument("配对模式要求对局数为偶数");
    }
    if (config.starts.empty()) {
        for (const Layouts* layouts : {&config.layouts_a, &config.layouts_b}) {
            for (std::size_t i = 0; i < layouts->size(); ++i) {
                if (!is_valid_layout((*layouts)[i])) {
                    throw std::invalid_argument("布阵 " + std::to_string(i) + " 不是 1~6 的排列");
                }
            }
        }
    }

    MatchResult result;
    result.games.reserve(static_cast<std::size_t>(config.games));

    // Once 用于复现“整批一条随机流”的基准口径；PerGame 让每一局都从同一种子重新开始。
    if (config.seed_policy == SeedPolicy::Once) {
        ai::set_random_seed(config.ai_seed);
    }

    const auto start = std::chrono::steady_clock::now();
    for (int index = 0; index < config.games; ++index) {
        const int group = config.paired ? index / 2 : index;
        const std::uint32_t group_seed = static_cast<std::uint32_t>(group);
        const std::uint32_t ai_seed = config.ai_seed + group_seed;
        const std::uint32_t dice_seed = config.dice_seed + group_seed;
        if (config.seed_policy == SeedPolicy::PerGame) {
            ai::set_random_seed(ai_seed);
        }

        const core::Side a_side = (index % 2 == 0) ? core::Side::Red : core::Side::Blue;
        const core::Side b_side = (a_side == core::Side::Red) ? core::Side::Blue : core::Side::Red;

        // 复用 core::Game 的门面：布阵、掷骰、走子结算与阶段校验都走同一份实现。
        core::Game game(dice_seed);
        std::optional<std::size_t> layout_a_index;
        std::optional<std::size_t> layout_b_index;
        if (config.starts.empty()) {
            const auto [layout_a, layout_a_pick] = pick_layout(config.layouts_a, group);
            const auto [layout_b, layout_b_pick] = pick_layout(config.layouts_b, group);
            layout_a_index = layout_a_pick;
            layout_b_index = layout_b_pick;
            game.prepare_new_game(core::Side::Red);
            game.submit_layout(a_side, layout_a);
            game.submit_layout(b_side, layout_b);
        } else {
            // 从指定局面开局：棋盘已定，跳过布阵提交；同组两局从同一局面出发。
            // 此路径没有布阵来源，记录里两个布阵下标保持空值。
            const std::size_t start_index = static_cast<std::size_t>(group) % config.starts.size();
            game.load_game(config.starts[start_index]);
        }

        int plies = 0;
        bool aborted = false;
        bool hit_ply_limit = false;
        std::string error;
        std::vector<double> move_ms;
        move_ms.reserve(static_cast<std::size_t>(config.max_plies));
        while (plies < config.max_plies) {
            const core::GameState& state = game.get_state();
            if (state.phase == core::Phase::GameOver) {
                break;
            }
            try {
                if (state.phase == core::Phase::ThrowingDice) {
                    game.roll_dice();
                } else if (state.phase != core::Phase::Player1Thinking &&
                           state.phase != core::Phase::Player2Thinking) {
                    aborted = true;
                    error = "当前阶段既不是掷骰也不是走子";
                    break;
                }
            } catch (const std::exception& exception) {
                aborted = true;
                error = std::string("掷骰失败: ") + exception.what();
                break;
            }

            core::rules::LegalMoveList moves;
            try {
                moves = core::rules::collect_legal_moves(game.get_state().rules_view());
            } catch (const std::exception& exception) {
                aborted = true;
                error = std::string("枚举合法着法失败: ") + exception.what();
                break;
            }
            if (moves.empty()) {
                aborted = true;
                error = "当前回合没有合法着法";
                break;
            }

            try {
                const core::GameState& thinking = game.get_state();
                const ai::PlayerConfig& spec =
                    (thinking.current_side == a_side) ? config.a : config.b;
                // 只计 AI 决策本身：掷骰、枚举与落子都不该算进思考预算。
                const auto thinking_start = std::chrono::steady_clock::now();
                const core::Move move = ai::decide_move(thinking, spec);
                const auto thinking_end = std::chrono::steady_clock::now();
                const std::chrono::duration<double, std::milli> elapsed =
                    thinking_end - thinking_start;
                move_ms.push_back(elapsed.count());
                game.make_move(move.from, move.to);
                ++plies;
            } catch (const std::exception& exception) {
                aborted = true;
                error = std::string("走子失败: ") + exception.what();
                break;
            }
        }
        const core::GameState& final_state = game.get_state();
        if (!aborted && final_state.phase != core::Phase::GameOver && plies >= config.max_plies) {
            hit_ply_limit = true;
        }

        GameRecord record;
        record.index = index;
        record.group = group;
        record.ai_seed = (config.seed_policy == SeedPolicy::Once) ? config.ai_seed : ai_seed;
        record.dice_seed = dice_seed;
        record.layout_a_index = layout_a_index;
        record.layout_b_index = layout_b_index;
        record.a_side = a_side;
        record.winner = final_state.winner;
        record.plies = plies;
        record.aborted = aborted;
        record.hit_ply_limit = hit_ply_limit;
        record.error = std::move(error);
        record.move_ms = std::move(move_ms);

        result.total_plies += plies;
        if (aborted) {
            ++result.errors;
        } else if (final_state.phase == core::Phase::GameOver && final_state.winner == a_side) {
            ++result.a_wins;
        } else if (final_state.phase == core::Phase::GameOver && final_state.winner == b_side) {
            ++result.b_wins;
        } else {
            ++result.draws;
        }
        result.games.push_back(std::move(record));
    }

    const auto end = std::chrono::steady_clock::now();
    const std::chrono::duration<double, std::milli> elapsed = end - start;
    result.elapsed_ms = elapsed.count();
    return result;
}

}  // namespace benchmark
