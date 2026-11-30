/// @file benchmarks/match_runner.h
/// @brief 两方 AI 的配对自对弈执行器：固定种子、交换红蓝、记录每局结果。
///
/// 职责：只跑一批对局并记录结果，不打印、不做统计推断、不读写存档。
/// 对局推进：复用 core::Game 的布阵、掷骰、走子结算与阶段校验，不复制状态机。
/// 线程：内部调用 ai::set_random_seed，使用进程级全局随机源，同一进程内不能并发调用。
/// 默认：期望搜索（竞速表）对期望搜索（竞速表）、200 局、8
/// 个内置布阵、配对并交换红蓝、每组重新播种。 前置：布局必须是 1~6 的排列；run_match
/// 在开赛前统一校验。

#pragma once

#include <array>
#include <cctype>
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
    PerGame,  ///< 每个配对组重新播种，单局结果不依赖批次内的先后顺序。
};

/// @brief 匹配赛的一轴：搜索算法。
enum class SearchKind {
    Random,          ///< 均匀随机走子，仅作为基线。
    Expectiminimax,  ///< 固定深度的期望搜索。
    Mcts,            ///< 带机会节点的蒙特卡洛树搜索。
};

/// @brief 匹配赛的另一轴：叶节点评估函数。
enum class EvalKind {
    Race,    ///< 手写竞速表。
    Ntuple,  ///< 离线训练的 n-tuple 价值网络。
};

/// @brief 全部搜索算法，供命令行生成候选列表。
inline constexpr std::array kSearchKinds = {SearchKind::Random, SearchKind::Expectiminimax,
                                            SearchKind::Mcts};

/// @brief 全部评估函数，供命令行生成候选列表。
inline constexpr std::array kEvalKinds = {EvalKind::Race, EvalKind::Ntuple};

/// @brief 一方的搜索 + 评估组合。
struct PlayerSpec {
    SearchKind search = SearchKind::Expectiminimax;  ///< 搜索算法
    EvalKind eval = EvalKind::Race;                  ///< 叶节点评估
    std::string weights_path;                        ///< n-tuple 权重路径；空表示默认路径
};

/// @brief 判断搜索算法枚举值是否合法。
[[nodiscard]] constexpr bool is_valid_search_kind(SearchKind kind) noexcept {
    return kind == SearchKind::Random || kind == SearchKind::Expectiminimax ||
           kind == SearchKind::Mcts;
}

/// @brief 判断评估函数枚举值是否合法。
[[nodiscard]] constexpr bool is_valid_eval_kind(EvalKind kind) noexcept {
    return kind == EvalKind::Race || kind == EvalKind::Ntuple;
}

/// @brief 判断一方组合是否可执行；随机档没有叶节点评估，只能配竞速表占位。
[[nodiscard]] constexpr bool is_valid_player(const PlayerSpec& spec) noexcept {
    if (!is_valid_search_kind(spec.search) || !is_valid_eval_kind(spec.eval)) {
        return false;
    }
    return spec.search != SearchKind::Random || spec.eval == EvalKind::Race;
}

/// @brief 搜索算法的稳定小写标记。
[[nodiscard]] inline std::string_view search_token(SearchKind kind) noexcept {
    switch (kind) {
        case SearchKind::Random:
            return "random";
        case SearchKind::Expectiminimax:
            return "expectiminimax";
        case SearchKind::Mcts:
            return "mcts";
    }
    return {};
}

/// @brief 评估函数的稳定小写标记。
[[nodiscard]] inline std::string_view eval_token(EvalKind kind) noexcept {
    switch (kind) {
        case EvalKind::Race:
            return "race";
        case EvalKind::Ntuple:
            return "ntuple";
    }
    return {};
}

/// @brief 大小写不敏感地比较两个 ASCII 标记。
[[nodiscard]] inline bool token_equals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(lhs[i])) !=
            std::tolower(static_cast<unsigned char>(rhs[i]))) {
            return false;
        }
    }
    return true;
}

/// @brief 解析搜索算法标记；无法识别时返回空。
[[nodiscard]] inline std::optional<SearchKind> parse_search_kind(std::string_view token) {
    if (token_equals(token, search_token(SearchKind::Random))) {
        return SearchKind::Random;
    }
    if (token_equals(token, search_token(SearchKind::Expectiminimax))) {
        return SearchKind::Expectiminimax;
    }
    if (token_equals(token, search_token(SearchKind::Mcts))) {
        return SearchKind::Mcts;
    }
    return std::nullopt;
}

/// @brief 解析评估函数标记；无法识别时返回空。
[[nodiscard]] inline std::optional<EvalKind> parse_eval_kind(std::string_view token) {
    if (token_equals(token, eval_token(EvalKind::Race))) {
        return EvalKind::Race;
    }
    if (token_equals(token, eval_token(EvalKind::Ntuple))) {
        return EvalKind::Ntuple;
    }
    return std::nullopt;
}

/// @brief 组合的展示名，用于摘要与报告。
[[nodiscard]] inline std::string player_name(const PlayerSpec& spec) {
    std::string name;
    switch (spec.search) {
        case SearchKind::Random:
            return "随机";
        case SearchKind::Expectiminimax:
            name = "期望搜索";
            break;
        case SearchKind::Mcts:
            name = "蒙特卡洛树搜索";
            break;
    }
    if (spec.eval == EvalKind::Ntuple) {
        name += " + n-tuple";
    }
    return name;
}

/// @brief 一局对局的结果与复现信息。
struct GameRecord {
    int index = 0;                         ///< 批次内局号，从 0 开始
    int group = 0;                         ///< 配对组号；未配对时等于局号
    std::uint32_t ai_seed = 0;             ///< 本局生效的 AI 随机种子
    std::uint32_t dice_seed = 0;           ///< 本局骰子随机源的种子
    std::size_t layout_index = 0;          ///< layouts 中的下标
    core::Side a_side = core::Side::None;  ///< A 方本局阵营
    core::Side winner = core::Side::None;  ///< 胜者；和棋或异常为 None
    int plies = 0;                         ///< 实际走子手数
    bool aborted = false;                  ///< 异常中断；error 说明原因
    bool hit_ply_limit = false;            ///< 达到 max_plies 仍未终局
    std::string error;                     ///< 异常原因；正常为空
};

/// @brief 一批对局的配置；默认值与 einstein_match 命令行保持一致。
struct MatchConfig {
    PlayerSpec a;                            ///< A 方搜索 + 评估组合
    PlayerSpec b;                            ///< B 方搜索 + 评估组合
    int games = kDefaultGames;               ///< 总局数；paired 为 true 时必须是偶数
    std::uint32_t ai_seed = kDefaultSeed;    ///< AI 随机源的基准种子
    std::uint32_t dice_seed = kDefaultSeed;  ///< 骰子随机源的基准种子
    Layouts layouts{kDefaultLayouts.begin(), kDefaultLayouts.end()};  ///< 参与轮换的布阵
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

/// @brief 按一方的搜索 + 评估组合选择一步走法。
/// @throws std::invalid_argument 组合非法或局面没有合法着法
/// @throws std::runtime_error n-tuple 权重缺失、格式不符或校验失败
[[nodiscard]] inline core::Move decide_for(const core::GameState& state, const PlayerSpec& spec) {
    switch (spec.search) {
        case SearchKind::Random:
            return ai::decide_move(state, ai::Level::Random);
        case SearchKind::Expectiminimax:
            if (spec.eval == EvalKind::Ntuple) {
                ai::SearchNtupleConfig config;
                config.weights_path = spec.weights_path;
                return ai::decide_move(state, config);
            }
            return ai::decide_move(state, ai::SearchConfig{});
        case SearchKind::Mcts:
            if (spec.eval == EvalKind::Ntuple) {
                ai::NtupleConfig config;
                config.weights_path = spec.weights_path;
                return ai::decide_move(state, config);
            }
            return ai::decide_move(state, ai::MctsConfig{});
    }
    throw std::invalid_argument("AI 搜索算法非法");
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
    if (!is_valid_player(config.a) || !is_valid_player(config.b)) {
        throw std::invalid_argument("AI 搜索/评估组合非法");
    }
    if (config.layouts.empty()) {
        throw std::invalid_argument("至少需要一个布阵");
    }
    if (config.paired && config.games % 2 != 0) {
        throw std::invalid_argument("配对模式要求对局数为偶数");
    }
    for (std::size_t i = 0; i < config.layouts.size(); ++i) {
        if (!is_valid_layout(config.layouts[i])) {
            throw std::invalid_argument("布阵 " + std::to_string(i) + " 不是 1~6 的排列");
        }
    }

    MatchResult result;
    result.games.reserve(static_cast<std::size_t>(config.games));

    // Once 用于复现“整批一条随机流”的基准口径；PerGame 让每组从同一种子重新开始。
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

        const std::size_t layout_index = static_cast<std::size_t>(group) % config.layouts.size();
        const Layout& layout = config.layouts[layout_index];
        const core::Side a_side = (index % 2 == 0) ? core::Side::Red : core::Side::Blue;
        const core::Side b_side = (a_side == core::Side::Red) ? core::Side::Blue : core::Side::Red;

        // 复用 core::Game 的门面：布阵、掷骰、走子结算与阶段校验都走同一份实现。
        core::Game game(dice_seed);
        game.prepare_new_game(core::Side::Red);
        game.submit_layout(core::Side::Red, layout);
        game.submit_layout(core::Side::Blue, layout);

        int plies = 0;
        bool aborted = false;
        bool hit_ply_limit = false;
        std::string error;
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

            std::vector<core::Move> moves;
            try {
                moves = core::rules::generate_legal_moves(game.get_state());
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
                const PlayerSpec& spec = (thinking.current_side == a_side) ? config.a : config.b;
                const core::Move move = decide_for(thinking, spec);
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
        record.layout_index = layout_index;
        record.a_side = a_side;
        record.winner = final_state.winner;
        record.plies = plies;
        record.aborted = aborted;
        record.hit_ply_limit = hit_ply_limit;
        record.error = std::move(error);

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
