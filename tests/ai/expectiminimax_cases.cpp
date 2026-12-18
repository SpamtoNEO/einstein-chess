/// @file tests/ai/expectiminimax_cases.cpp
/// @brief 检查机会节点、置换表、迭代加深和预算中止。

#include <cmath>
#include <cstddef>

#include "ai/ai.h"
#include "ai/expectiminimax.h"
#include "ai/ntuple.h"
#include "ai/piece_positions.h"
#include "ai/transposition.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/rules.h"
#include "game_fixture.h"
#include "search_cases.h"
#include "test_support.h"

using test_support::expect;
using test_support::make_thinking_state;
using test_support::put_piece;

namespace {

ai::detail::TranspositionTable::Key table_key(const core::GameState& state, int depth) {
    return {ai::detail::PiecePositions(state.board), state.current_side, depth};
}

core::GameState budget_test_state() {
    core::GameState state = make_thinking_state(core::Side::Red, 2);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 2);
    put_piece(state, {0, 4}, core::Side::Blue, 1);
    put_piece(state, {1, 4}, core::Side::Blue, 2);
    return state;
}

void check_table_keys_and_replacement() {
    // 置换表只缓存机会节点：键含深度与行棋方，不含骰点。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 4}, core::Side::Blue, 1);

    ai::detail::TranspositionTable table(2);
    table.store(table_key(state, 3), {0.25, false});
    ai::detail::SearchValue value;
    expect(table.lookup(table_key(state, 3), value) && value.score == 0.25 && !value.solved,
           "置换表保留评分仍依赖静态评估的信息");
    expect(!table.lookup(table_key(state, 2), value), "置换表不命中不同深度");
    expect(!table.lookup(table_key(state, 0), value), "置换表不缓存叶子层");

    core::GameState other_side = state;
    other_side.current_side = core::Side::Blue;
    expect(!table.lookup(table_key(other_side, 3), value), "置换表不命中不同行棋方");

    // 骰点不参与机会节点键：同一棋盘/行棋方/深度应复用。
    core::GameState other_dice = state;
    other_dice.current_dice = 4;
    expect(table.lookup(table_key(other_dice, 3), value), "置换表忽略骰点");

    // 一个桶强制所有键冲突。两项同深时仍须核对完整棋盘。
    ai::detail::TranspositionTable tiny(1);
    const auto a = table_key(state, 3);
    auto another = state;
    put_piece(another, {0, 0}, core::Side::Red, 6);
    const auto b = table_key(another, 3);
    const auto shallow = table_key(another, 1);
    const auto deep = table_key(state, 5);
    tiny.begin_turn(core::Side::Red, true);
    tiny.store(a, {0.5, false});
    expect(!tiny.lookup(b, value), "同桶同深的不同棋盘不混用");
    tiny.store(b, {0.75, false});
    tiny.store(b, {0.25, true});
    expect(tiny.lookup(b, value) && value.score == 0.25 && value.solved && tiny.size() == 2,
           "覆盖已有键时同时更新评分和算到底标记");
    tiny.store(shallow, {0.1, false});
    expect(tiny.full_skips() == 1 && !tiny.lookup(shallow, value), "本回合保留更深的两项");
    tiny.store(deep, {0.6, false});
    tiny.begin_turn(core::Side::Red, true);
    tiny.begin_turn(core::Side::Red, true);
    expect(tiny.lookup(b, value) && value.solved, "隔两个己方回合仍可命中，命中后刷新回合");
    tiny.store(shallow, {0.1, false});
    expect(!tiny.lookup(deep, value) && tiny.lookup(b, value) && tiny.lookup(shallow, value),
           "即使结果更深，也优先替换较久没用的记录");
    tiny.begin_turn(core::Side::Blue, true);
    expect(!tiny.lookup(b, value), "换根方时旧评分失效");
    tiny.store(b, {0.25, true});
    tiny.begin_turn(core::Side::Blue, false);
    expect(!tiny.lookup(b, value), "关闭四子表后不能复用开表时的结果");
    tiny.store(b, {0.25, true});
    tiny.clear();
    expect(tiny.size() == 0 && !tiny.lookup(b, value), "新局不命中旧记录");
    tiny.store(a, {0.5, false});
    tiny.store(b, {0.75, false});
    tiny.store(deep, {0.6, false});
    expect(!tiny.lookup(a, value) && tiny.lookup(b, value), "清表后同深替换顺序与新表一致");
}

void check_full_depth_key() {
    // 深度键必须完整：255/256/270 不能互相覆盖或命中。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 4}, core::Side::Blue, 1);

    ai::detail::TranspositionTable table;
    ai::detail::SearchValue value;
    table.store(table_key(state, 255), {0.255, false});
    table.store(table_key(state, 256), {0.256, false});
    table.store(table_key(state, 270), {0.270, true});
    expect(table.lookup(table_key(state, 255), value) && value.score == 0.255,
           "置换表深度 255 独立");
    expect(table.lookup(table_key(state, 256), value) && value.score == 0.256,
           "置换表深度 256 独立");
    expect(table.lookup(table_key(state, 270), value) && value.score == 0.270,
           "置换表深度 270 独立");
}

void check_dice_multiplicity() {
    // 掷出 2 或 3 都能选红 1 和红 4。按棋子去重后，这两个骰面仍要各算一次。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 2}, core::Side::Red, 4);
    put_piece(state, {1, 1}, core::Side::Blue, 1);
    const double win = ai::detail::search_move_node(state, 1, core::Side::Red);
    state.current_dice = 4;
    expect(ai::detail::search_move_node(state, 1, core::Side::Red) == 0.0,
           "红 4 走完后蓝方必能进角，竞速评分为零");
    state.phase = core::Phase::ThrowingDice;
    state.current_dice.reset();
    // 掷出 4、5、6 仍然只能走零分的红 4。
    const double score = ai::detail::search_chance_node(state, 1, core::Side::Red);
    expect(std::abs(score - win / 2) < 1e-12, "零分棋子仍在场，不能把它的骰面都让给红 1");
    for (const auto root : {core::Side::Red, core::Side::Blue}) {
        double sum = 0.0;
        auto rolled = state;
        rolled.phase = core::Phase::Thinking;
        for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
            rolled.current_dice = dice;
            sum += ai::detail::search_move_node(rolled, 2, root);
        }
        const double value = ai::detail::search_chance_node(state, 2, root);
        expect(std::abs(value - sum / core::kDiceFaceCount) < 1e-12,
               "按棋子去重与逐骰搜索的平均分一致");
    }
}

void check_shared_race_evaluation() {
    // 红方走完后，蓝 1 和蓝 4 各能走到三个空格。竞速表只会看到三组距离，
    // 分别是都不变、蓝 1 走近、蓝 4 走近。每步红棋还要计入一次蓝方掷骰节点。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {3, 2}, core::Side::Blue, 1);
    put_piece(state, {4, 1}, core::Side::Blue, 4);
    ai::ExpectiminimaxConfig options;
    options.max_depth = 2;
    const auto race = ai::detail::choose_expectiminimax(state, options);
    expect(race.stats.nodes == 3 * (1 + 3) && !race.stats.solved,
           "每个掷骰局面只评估三组不同的距离，复用估分仍未算到底");
    const ai::detail::NtupleWeights weights;
    const auto ntuple = ai::detail::choose_expectiminimax(state, options, &weights);
    expect(ntuple.stats.nodes == 3 * (1 + 6), "n-tuple 按具体落点分别评估");
}

void check_winning_capture() {
    // 向下和右下都能走近一格，但只有右下能吃掉蓝方最后一子。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {1, 2}, core::Side::Red, 1);
    put_piece(state, {2, 3}, core::Side::Blue, 1);
    state.phase = core::Phase::ThrowingDice;
    state.current_dice.reset();
    expect(ai::detail::search_chance_node(state, 1, core::Side::Red) > 1.0,
           "吃光对手按终局计分，不能复用走到空格的评分");

    state.board.at({2, 3}) = {};
    put_piece(state, {3, 2}, core::Side::Blue, 1);
    expect(ai::detail::search_chance_node(state, 2, core::Side::Red) == 1.0,
           "多搜一层时向下会被吃，右下能抢先到达，必须分别搜索");
}

void check_search_cache_hits() {
    // 真实搜索命中：第二次调用必须命中，且与无表结果一致。
    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 4}, core::Side::Blue, 1);

    ai::detail::TranspositionTable table(4096);
    const double plain_value = ai::detail::search_chance_node(state, 3, core::Side::Red);
    const double first_value =
        ai::detail::search_chance_node(state, 3, core::Side::Red, nullptr, &table);
    const std::size_t first_hits = table.hits();
    const std::size_t first_size = table.size();
    const double second_value =
        ai::detail::search_chance_node(state, 3, core::Side::Red, nullptr, &table);

    expect(std::fabs(first_value - plain_value) < 1e-12, "置换表不改变机会节点根值");
    expect(std::fabs(second_value - plain_value) < 1e-12, "置换表第二次搜索根值一致");
    expect(table.hits() > first_hits, "置换表第二次搜索发生命中");
    expect(table.size() == first_size, "置换表第二次搜索不重复插入");
    ai::detail::SearchValue cached;
    expect(table.lookup(table_key(state, 3), cached) && cached.solved,
           "红方即使先直走，第二次也必然进角，三层已能算到底");

    // 预先缓存两个非终局分支。第二层只能看到蓝方回应，轮到红方时仍要估分。
    for (core::Pos to : {core::Pos{3, 4}, core::Pos{4, 3}}) {
        const auto child = core::apply_move_and_settle(state, {3, 3}, to);
        [[maybe_unused]] const double ignored =
            ai::detail::search_chance_node(child, 1, core::Side::Red, nullptr, &table);
    }
    const auto hits = table.hits();
    [[maybe_unused]] const double ignored =
        ai::detail::search_chance_node(state, 2, core::Side::Red, nullptr, &table);
    expect(table.hits() == hits + 2 && table.lookup(table_key(state, 2), cached) && !cached.solved,
           "所有非终局分支都命中缓存时仍须传回未算到底的标记");
}

void check_iterative_deepening() {
    // 迭代加深：预算充足时到达最大深度，并与固定深度结果一致。
    const auto state = budget_test_state();

    ai::ExpectiminimaxConfig options;
    options.min_depth = 1;
    options.max_depth = 4;
    // 两项预算都为零时只搜固定深度，无法覆盖逐层加深。
    options.node_budget = ai::kMaxNodeBudget;
    const ai::detail::SearchOutcome outcome = ai::detail::choose_expectiminimax(state, options);
    expect(outcome.stats.depth_reached == 4, "预算充足时到达最大深度");
    expect(!outcome.stats.solved, "达到深度上限时仍有分支需要估分");
    expect(outcome.stats.nodes > 0, "迭代加深统计到节点数");
    // 机会节点单独计数：数量应介于 0 与总节点数之间，且深度 4 必然出现。
    expect(outcome.stats.chance_nodes > 0, "统计到机会节点数");
    expect(outcome.stats.chance_nodes <= outcome.stats.nodes, "机会节点数不超过总节点数");
    expect(outcome.stats.tt_full_skips == 0, "小残局逐层加深时没有因桶冲突而放弃写入");
    expect(outcome.move == ai::detail::choose_expectiminimax(state, 4, nullptr),
           "预算充足时与固定深度结果一致");
}

void check_solved_tree() {
    // 红方斜走立即获胜，另外两步都让蓝方下一手进角。第二层才知道所有分支的结局。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {3, 3}, core::Side::Red, 1);
    put_piece(state, {0, 1}, core::Side::Blue, 1);
    ai::ExpectiminimaxConfig options;
    options.node_budget = 100;
    const auto result = ai::detail::choose_expectiminimax(state, options);
    expect(result.stats.solved && result.stats.depth_reached == 2, "全树到达终局后停止加深");
    expect(result.move == core::Move{{3, 3}, {4, 4}}, "提前停止采用本轮完整结果");

    options.max_depth = 0;
    options.node_budget = result.stats.nodes;
    const auto partial = ai::detail::choose_expectiminimax(state, options);
    expect(!partial.stats.solved && partial.stats.depth_reached == 1,
           "最后一个分支被预算打断时不能标成已算到底");

    const auto child = core::apply_move_and_settle(state, {3, 3}, {3, 4});
    ai::detail::TranspositionTable table;
    const double score = ai::detail::search_chance_node(child, 1, core::Side::Red, nullptr, &table);
    ai::detail::SearchValue cached;
    expect(table.lookup(table_key(child, 1), cached) && cached.solved && cached.score == score,
           "置换表保留全部到达终局的搜索结果");
}

void check_solved_by_endgame_table() {
    // 红 1 的三个目标格都有棋子。无论吃哪一枚，剩下的四子都能直接查表。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 1);
    put_piece(state, {3, 2}, core::Side::Red, 2);
    put_piece(state, {2, 3}, core::Side::Red, 3);
    put_piece(state, {3, 3}, core::Side::Blue, 1);
    put_piece(state, {4, 4}, core::Side::Blue, 2);
    ai::ExpectiminimaxConfig options;
    options.node_budget = 100;
    options.max_depth = 0;
    const auto result = ai::detail::choose_expectiminimax(state, options, nullptr,
                                                          ai::detail::endgame::Probe(state.board));
    expect(result.stats.solved && result.stats.depth_reached == 1,
           "所有走法都查到表时第一层即可停止");
    const auto without = ai::detail::choose_expectiminimax(state, options);
    expect(!without.stats.solved && without.stats.depth_reached > 1, "关表时同一局面仍需继续搜索");
}

void check_unlimited_depth() {
    // 两枚棋子各自沿棋盘边缘绕行，可以走满 14 手仍不分胜负。第 15 手红方必到终点。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {4, 4}, core::Side::Blue, 1);
    auto options = ai::kBotzoneConfig.expectiminimax;
    options.time_budget_ms = 0;
    options.node_budget = ai::kMaxNodeBudget;
    const auto result = ai::detail::choose_expectiminimax(state, options);
    expect(result.stats.solved && result.stats.depth_reached == 15,
           "不限深度时跨过八层，直到最长分支也结束");
}

void check_node_budget() {
    // 节点预算耗尽：停在较浅的完整层，仍返回合法着法。
    const auto state = budget_test_state();

    ai::ExpectiminimaxConfig options;
    options.min_depth = 1;
    options.max_depth = 6;
    options.node_budget = 50;
    const ai::detail::SearchOutcome outcome = ai::detail::choose_expectiminimax(state, options);
    expect(outcome.stats.nodes <= 50, "节点数不超过预算");
    expect(outcome.stats.depth_reached < 6, "预算耗尽时达不到最大深度");
    expect(outcome.stats.depth_reached >= 1, "该局面的预算足以完成第一层");
    expect(outcome.move ==
               ai::detail::choose_expectiminimax(state, outcome.stats.depth_reached, nullptr),
           "未完成的搜索层不覆盖上一个完整深度的走法");
    expect(core::rules::check_move(state.rules_view(), outcome.move.from, outcome.move.to).empty(),
           "预算耗尽时返回合法着法");
}

void check_interrupted_first_depth() {
    // 三个局面的胜着都排在最后。预算为 1 和 2 时，分别有零手和一手已经算完。
    auto red = make_thinking_state(core::Side::Red, 1);
    put_piece(red, {3, 3}, core::Side::Red, 1);
    put_piece(red, {0, 3}, core::Side::Red, 2);
    put_piece(red, {0, 1}, core::Side::Blue, 1);
    put_piece(red, {2, 0}, core::Side::Blue, 2);
    put_piece(red, {1, 1}, core::Side::Blue, 3);
    auto blue = make_thinking_state(core::Side::Blue, 1);
    put_piece(blue, {1, 1}, core::Side::Blue, 1);
    put_piece(blue, {4, 1}, core::Side::Blue, 2);
    put_piece(blue, {4, 3}, core::Side::Red, 1);
    put_piece(blue, {2, 4}, core::Side::Red, 2);
    put_piece(blue, {3, 3}, core::Side::Red, 3);
    auto capture = make_thinking_state(core::Side::Red, 1);
    put_piece(capture, {2, 2}, core::Side::Red, 1);
    put_piece(capture, {3, 3}, core::Side::Blue, 1);

    ai::PlayerConfig config;
    for (const int budget : {1, 2}) {
        config.expectiminimax.node_budget = budget;
        expect(ai::decide_move(red, config) == core::Move{{3, 3}, {4, 4}},
               "首层中断仍能发现红方进角");
        expect(ai::decide_move(blue, config) == core::Move{{1, 1}, {0, 0}},
               "首层中断仍能发现蓝方进角");
        const auto result = ai::detail::choose_expectiminimax(capture, config.expectiminimax);
        expect(result.move == core::Move{{2, 2}, {3, 3}}, "首层中断仍能吃光对方");
        expect(
            result.stats.nodes == budget && result.stats.depth_reached == 0 && !result.stats.solved,
            "补查胜着不消耗搜索节点，也不算完成一层");
    }
}

void check_move_order() {
    // 红方斜走在枚举中排最后，但第一层选中了它。蓝方在边线上，只有一步回应。
    auto state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {4, 0}, core::Side::Blue, 1);
    ai::detail::TranspositionTable table(1);
    ai::ExpectiminimaxConfig options;
    // 第一层估分三次，第二层只够算完一个分支（掷骰和回应各一次），第六个节点中断。
    options.node_budget = 6;
    const auto result = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
    const core::Move diagonal{{0, 0}, {1, 1}};
    expect(result.stats.depth_reached == 1 && result.move == diagonal,
           "第二层中断后沿用第一层选中的斜走");
    const auto child = core::apply_move_and_settle(state, diagonal.from, diagonal.to);
    ai::detail::SearchValue cached;
    expect(table.size() == 1 && table.lookup(table_key(child, 1), cached),
           "加深时先算完上一层选中的走法并缓存结果");
}

void check_partial_node() {
    // 只进入第一步的掷骰节点和它的第一个分支，预算就耗尽。该节点尚无完整评分。
    const auto state = budget_test_state();
    ai::detail::TranspositionTable table(4096);
    ai::ExpectiminimaxConfig options;
    options.min_depth = 3;
    options.max_depth = 3;
    options.node_budget = 2;
    const auto partial = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
    expect(partial.stats.depth_reached == 0 && table.size() == 0, "被打断的分支不能写入缓存");

    options.node_budget = 0;
    const auto first = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
    const auto again = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
    expect(again.move == first.move && again.stats.nodes < first.stats.nodes,
           "完整子树可以跨手复用");
    const ai::detail::NtupleWeights weights;
    const auto changed = ai::detail::choose_expectiminimax(state, options, &weights, {}, &table);
    const auto independent = ai::detail::choose_expectiminimax(state, options, &weights);
    expect(changed.move == independent.move && changed.stats.nodes == independent.stats.nodes,
           "切换评估函数后不复用竞速表的结果");
    const auto back = ai::detail::choose_expectiminimax(state, options, nullptr, {}, &table);
    expect(back.move == first.move && back.stats.nodes == first.stats.nodes,
           "切回竞速表后也不复用权重评估的结果");
}

void check_repeatable_budget() {
    // 节点预算口径确定：同样输入两次调用得到同样的节点数与着法。
    const auto state = budget_test_state();

    ai::ExpectiminimaxConfig options;
    options.min_depth = 1;
    options.max_depth = 8;
    options.node_budget = 5000;
    const ai::detail::SearchOutcome first = ai::detail::choose_expectiminimax(state, options);
    const ai::detail::SearchOutcome second = ai::detail::choose_expectiminimax(state, options);
    expect(first.stats.nodes == second.stats.nodes, "节点预算耗尽的节点数确定");
    expect(first.stats.depth_reached == second.stats.depth_reached, "节点预算耗尽的深度确定");
    expect(first.move == second.move, "节点预算耗尽的着法确定");
}

void check_config_limits() {
    // 搜索配置校验：深度阶梯与预算的取值范围。
    ai::PlayerConfig config;
    expect(ai::is_valid_player_config(config), "默认搜索配置合法");

    config.expectiminimax.min_depth = 0;
    expect(!ai::is_valid_player_config(config), "拒绝 min_depth 小于 1");
    config.expectiminimax.min_depth = 3;
    config.expectiminimax.max_depth = 2;
    expect(!ai::is_valid_player_config(config), "拒绝 min_depth 大于 max_depth");
    config.expectiminimax.min_depth = 1;
    config.expectiminimax.max_depth = 0;
    expect(!ai::is_valid_player_config(config), "没有预算时必须给出固定深度");
    config.expectiminimax.node_budget = 100;
    expect(ai::is_valid_player_config(config), "有节点预算时可以不设深度上限");
    config.expectiminimax.min_depth = ai::kMaxSearchDepth + 1;
    expect(!ai::is_valid_player_config(config), "不限深度也要校验起始深度");
    config.expectiminimax.min_depth = 1;
    config.expectiminimax.max_depth = -1;
    expect(!ai::is_valid_player_config(config), "拒绝负数搜索深度");
    config.expectiminimax.max_depth = 5;
    config.expectiminimax.node_budget = -1;
    expect(!ai::is_valid_player_config(config), "拒绝负数节点预算");
    config.expectiminimax.node_budget = 0;
    config.expectiminimax.time_budget_ms = -1;
    expect(!ai::is_valid_player_config(config), "拒绝负数墙钟预算");
}

void check_time_budget() {
    // 墙钟预算耗尽：标记被截断、仍返回合法着法，且节点预算为 0 时也会开启迭代加深。
    auto state = make_thinking_state(core::Side::Red, 1);
    state.board.setup_custom(core::Side::Red, ai::decide_layout());
    state.board.setup_custom(core::Side::Blue, ai::decide_layout());

    ai::ExpectiminimaxConfig options;
    options.min_depth = 1;
    options.max_depth = 0;
    options.time_budget_ms = 1;
    const ai::detail::SearchOutcome outcome = ai::detail::choose_expectiminimax(state, options);
    expect(outcome.stats.time_aborted, "墙钟耗尽时标记被截断");
    expect(!outcome.stats.solved, "超时回退不能标记为算到底");
    expect(core::rules::check_move(state.rules_view(), outcome.move.from, outcome.move.to).empty(),
           "墙钟耗尽时返回合法着法");
}

}  // namespace

void search_cases::check_expectiminimax() {
    check_table_keys_and_replacement();
    check_full_depth_key();
    check_dice_multiplicity();
    check_shared_race_evaluation();
    check_winning_capture();
    check_search_cache_hits();
    check_iterative_deepening();
    check_solved_tree();
    check_solved_by_endgame_table();
    check_unlimited_depth();
    check_node_budget();
    check_interrupted_first_depth();
    check_move_order();
    check_partial_node();
    check_repeatable_budget();
    check_config_limits();
    check_time_budget();
}
