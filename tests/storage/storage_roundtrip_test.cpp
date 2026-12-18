/// @file tests/storage/storage_roundtrip_test.cpp
/// @brief 存档往返回归：全部局面字段经序列化往返后逐字段一致。
///
/// 验证槽位、档位、骰子续局、跨实例持久化与坏表保护。损坏文本由 save_format_test 检查。

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ai/ai.h"
#include "core/game_state.h"
#include "core/types.h"
#include "game_fixture.h"
#include "storage/save_manager.h"
#include "storage/sqlite_wrapper.h"
#include "test_directory.h"
#include "test_support.h"

using test_support::expect;
using test_support::same_state;

namespace {

constexpr const char* kDbPath = "test_storage_roundtrip.db";
/// @brief 专门验证同一秒存档排序的临时数据库，避免污染主夹具。
constexpr const char* kSortDbPath = "test_storage_roundtrip_sort.db";

/// @brief 满盘局面：红蓝双方各 6 枚棋子都在初始格，用来同时验证正负号编码。
core::GameState make_full_state() {
    core::GameState state;
    state.player1_side = core::Side::Blue;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Thinking;
    state.current_dice = 6;
    state.winner = core::Side::None;
    state.player1_ready = true;
    state.player2_ready = true;

    state.board.setup_custom(core::Side::Red, {1, 2, 3, 4, 5, 6});
    state.board.setup_custom(core::Side::Blue, {6, 5, 4, 3, 2, 1});
    return state;
}

/// @brief 布阵阶段：无骰子、双方 ready 不一致、棋盘只有部分棋子。
core::GameState make_layout_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::None;
    state.phase = core::Phase::LayOut;
    state.winner = core::Side::None;
    state.player1_ready = false;
    state.player2_ready = true;

    state.board.setup_custom(core::Side::Blue, {1, 2, 3, 4, 5, 6});
    return state;
}

/// @brief 终局：蓝方占角获胜、无骰子、双方 ready 均为真。
core::GameState make_game_over_state() {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::None;
    state.phase = core::Phase::GameOver;
    state.winner = core::Side::Blue;
    state.player1_ready = true;
    state.player2_ready = true;

    state.board.at({0, 0}) = {core::Side::Blue, 1};
    state.board.at({0, 1}) = {core::Side::Red, 2};
    state.board.at({4, 4}) = {core::Side::Blue, 3};
    return state;
}

/// @brief 读档是否抛出 std::runtime_error（损坏数据统一用这个异常报告）。
bool load_throws(storage::SaveManager& manager, const std::string& slot) {
    try {
        [[maybe_unused]] const auto& ignored = manager.load_game(slot);
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

/// @brief 不完整的表必须在首次操作时被拒绝，原来的存档和库版本都要保留。
void check_invalid_schema(const std::string& columns) {
    storage::Database db(kDbPath);
    storage::Statement(db, "CREATE TABLE saves (" + columns + ");").step();
    storage::Statement(db, "INSERT INTO saves (name, data) VALUES ('slot', 'original');").step();

    storage::SaveManager manager(kDbPath);
    expect(load_throws(manager, "missing"), "存档表损坏时读档报错");
    bool list_rejected = false;
    try {
        [[maybe_unused]] const auto names = manager.list_saves();
    } catch (const std::runtime_error&) {
        list_rejected = true;
    }
    expect(list_rejected, "存档表损坏时拒绝列出存档");
    bool rejected = false;
    try {
        manager.save_game("slot", make_full_state(), ai::kDefaultLevel, core::RngState{});
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected, "坏表拒绝同名保存");

    storage::Statement rows(db, "SELECT data FROM saves;");
    expect(rows.step() && rows.column_text(0) == "original" && !rows.step(),
           "被拒绝的保存既不覆盖也不追加记录");
    storage::Statement version(db, "PRAGMA user_version;");
    expect(version.step() && version.column_int(0) == 0, "坏表不写入当前版本标记");
}

}  // namespace

int main() {
    const test_support::TestDirectory sandbox;
    {
        storage::SaveManager manager(":memory:");
        const auto state = make_full_state();
        for (const auto search : ai::kSearchKinds) {
            auto config = ai::custom_defaults(search);
            if (ai::supports_endgame(search)) {
                config.eval = ai::EvalKind::Ntuple;
                config.weights_path = R"(D:\棋局 数据\权重.bin)";
                config.use_endgame_table = false;
            }
            config.expectiminimax = {0, 4, 150000, 600};
            config.mcts = {123, 0, 1.2345678901234567};
            config.graph.max_nodes = 27000;
            manager.save_game("自定义", state, ai::Opponent(config), {99, 2});
            const auto saved = manager.load_game("自定义");
            expect(saved && !saved->opponent.level() && saved->rng.seed == 99 &&
                       saved->rng.rolls == 2 && same_state(saved->state, state),
                   "自定义对手连同局面和骰序一起恢复");
            if (!saved) {
                continue;
            }
            const auto& actual = saved->opponent.config();
            expect(actual.search == search && actual.eval == config.eval &&
                       actual.endgame_enabled() == config.endgame_enabled() &&
                       actual.weights_path == config.weights_path,
                   "读取自定义算法、评估和带空格的路径不依赖权重文件在场");
            if (search == ai::SearchKind::Expectiminimax) {
                const auto& options = actual.expectiminimax;
                expect(options.max_depth == 0 && options.min_depth == 4 &&
                           options.node_budget == 150000 && options.time_budget_ms == 600,
                       "恢复逐层加深的两项预算与深度");
            } else if (search == ai::SearchKind::Mcts) {
                expect(actual.mcts.playouts == 123 && actual.mcts.leaf_search_depth == 0 &&
                           actual.mcts.exploration == config.mcts.exploration,
                       "模拟次数、补搜深度和探索系数无损恢复");
            } else if (search == ai::SearchKind::Graph) {
                expect(actual.graph.max_nodes == 27000, "恢复图节点预算");
            }
        }
    }
    {
        storage::SaveManager manager(":memory:");
        const auto full = make_full_state();
        constexpr core::RngState rng{7, 3};
        for (const auto level : ai::kAllLevels) {
            manager.save_game(ai::level_name(level), full, level, rng);
        }
        for (const auto level : ai::kAllLevels) {
            const auto saved = manager.load_game(ai::level_name(level));
            expect(saved && saved->opponent.level() == level && same_state(saved->state, full),
                   "各档位独立保存并恢复局面");
            expect(saved && saved->rng.seed == rng.seed && saved->rng.rolls == rng.rolls,
                   "随机种子和已掷次数一起恢复");
        }
    }

    {
        storage::SaveManager manager(kDbPath);

        const core::GameState full = make_full_state();
        const core::GameState layout = make_layout_state();
        const core::GameState game_over = make_game_over_state();

        manager.save_game("完整对局", full, ai::Level::Random, core::RngState{});
        manager.save_game("终局", game_over, ai::kDefaultLevel, core::RngState{});

        // 两种可恢复阶段各自完整往返，棋盘每一格与可选骰子都要一致。
        const auto full_saved = manager.load_game("完整对局");
        expect(full_saved.has_value(), "完整存档可读");
        expect(full_saved && same_state(full_saved->state, full), "完整存档的棋盘与骰子逐格往返");
        expect(full_saved && full_saved->opponent.level() == ai::Level::Random, "完整存档恢复档位");

        const auto over_saved = manager.load_game("终局");
        expect(over_saved && same_state(over_saved->state, game_over), "终局存档往返胜者与空骰子");
        expect(over_saved && over_saved->opponent.level() == ai::kDefaultLevel,
               "终局存档恢复默认档");

        // 同名保存必须覆盖旧局面，而不是新增一行或保留旧数据。
        manager.save_game("完整对局", game_over, ai::Level::Search, core::RngState{});
        const auto overwritten = manager.load_game("完整对局");
        expect(overwritten && same_state(overwritten->state, game_over), "同名存档覆盖旧局面");
        expect(overwritten && overwritten->opponent.level() == ai::Level::Search,
               "覆盖同名存档同时更新档位");

        // 列表应恰好有两个槽位；同名覆盖不能产生重复项。
        const auto names = manager.list_saves();
        expect(names.size() == 2, "list_saves 恰好返回两个槽位");
        expect(std::find(names.begin(), names.end(), "完整对局") != names.end(),
               "列表包含被覆盖的槽位");
        expect(std::find(names.begin(), names.end(), "终局") != names.end(), "列表包含终局槽位");
        expect(std::count(names.begin(), names.end(), "完整对局") == 1, "覆盖后的槽位不重复");

        // 不存在的槽位返回空 optional，而不是抛异常。
        expect(!manager.load_game("不存在的档位").has_value(), "不存在的槽位返回 nullopt");

        // 保存前也要校验：不能把"能序列化但语义不自洽"的局面写进数据库。
        //    这里复用满盘局面，只把发起方写成 None；若 serialize 没有校验，
        //    下一次 load_game 才会失败，问题被推迟到读档时。
        core::GameState invalid = full;
        invalid.player1_side = core::Side::None;
        bool save_threw = false;
        try {
            manager.save_game("非法局面", invalid, ai::kDefaultLevel, core::RngState{});
        } catch (const std::invalid_argument&) {
            save_threw = true;
        }
        expect(save_threw, "save_game 拒绝语义非法的局面");

        // 布阵阶段没有可恢复的 UI 流程，必须在写库前拒绝。
        bool layout_save_threw = false;
        try {
            manager.save_game("布阵阶段", layout, ai::Level::Search, core::RngState{});
        } catch (const std::invalid_argument&) {
            layout_save_threw = true;
        }
        expect(layout_save_threw, "save_game 拒绝布阵阶段局面");

        // 非法 AI 档位不能写进库，也不能覆盖同名槽位。
        bool invalid_level_threw = false;
        try {
            manager.save_game("终局", game_over, static_cast<ai::Level>(99), core::RngState{});
        } catch (const std::invalid_argument&) {
            invalid_level_threw = true;
        }
        expect(invalid_level_threw, "save_game 拒绝未知档位");
        const auto preserved = manager.load_game("终局");
        expect(preserved && same_state(preserved->state, game_over) &&
                   preserved->opponent.level() == ai::kDefaultLevel,
               "非法档位不覆盖已有槽位");

        // 非法局面、布阵阶段、非法档位被拒绝后，列表数量保持不变。
        expect(manager.list_saves().size() == 2, "被拒绝的保存不新增槽位");
    }

    // 关闭连接后重新打开同一个数据库，数据仍应完整存在（真正的持久化）。
    {
        storage::SaveManager reopened(kDbPath);
        const core::GameState game_over = make_game_over_state();
        const auto saved = reopened.load_game("完整对局");
        expect(saved && same_state(saved->state, game_over), "重开数据库后局面仍在");
        expect(saved && saved->opponent.level() == ai::Level::Search, "重开数据库后档位仍在");
    }

    // 连接全部析构后再删文件，否则 Windows 上会因文件被占用而失败。
    std::remove(kDbPath);

    // 缺时间列会导致存档列表无法排序。非唯一的槽位名会使同名覆盖失效。
    for (const char* columns :
         {"name TEXT PRIMARY KEY, data TEXT", "name TEXT, data TEXT, timestamp DATETIME",
          "name TEXT, data TEXT, timestamp DATETIME, PRIMARY KEY(name, data)"}) {
        check_invalid_schema(columns);
        std::remove(kDbPath);
    }

    // 同一秒保存多个槽位时，名称必须作为稳定的次级排序键。
    {
        storage::SaveManager manager(kSortDbPath);
        const core::GameState state = make_full_state();
        manager.save_game("beta", state, ai::kDefaultLevel, core::RngState{});
        manager.save_game("alpha", state, ai::kDefaultLevel, core::RngState{});
    }
    {
        storage::Database db(kSortDbPath);
        storage::Statement stmt(db, "UPDATE saves SET timestamp = '2026-01-01 00:00:00';");
        stmt.step();
    }
    {
        storage::SaveManager manager(kSortDbPath);
        const auto names = manager.list_saves();
        expect(names.size() == 2 && names[0] == "alpha" && names[1] == "beta",
               "同一秒的存档按名称排序");
    }

    return test_support::finish();
}
