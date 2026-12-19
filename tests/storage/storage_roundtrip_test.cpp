/// @file tests/storage/storage_roundtrip_test.cpp
/// @brief 验证存档保存与读取、对手配置、骰序恢复和库结构检查。

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ai/ai.h"
#include "ai/opponent.h"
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
// 同秒排序测试会改写保存时间，单独使用一个数据库。
constexpr const char* kSortDbPath = "test_storage_roundtrip_sort.db";

// 双方棋子齐全，覆盖全部正负编号。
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

// 只有蓝方提交了布阵。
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

bool load_throws(storage::SaveManager& manager, std::int64_t id) {
    try {
        [[maybe_unused]] const auto& ignored = manager.load_game(id);
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

// 遇到不完整的表要拒绝使用，同时保留已有存档和库版本。
void check_invalid_schema(const std::string& columns) {
    const test_support::TestDirectory sandbox;
    storage::Database db(kDbPath);
    storage::Statement(db, "CREATE TABLE saves (" + columns + ");").step();
    storage::Statement(db, "INSERT INTO saves (name, data) VALUES ('slot', 'original');").step();

    storage::SaveManager manager(kDbPath);
    expect(load_throws(manager, 1), "存档表损坏时读档报错");
    bool list_rejected = false;
    try {
        [[maybe_unused]] const auto ignored = manager.list_saves();
    } catch (const std::runtime_error&) {
        list_rejected = true;
    }
    expect(list_rejected, "存档表损坏时拒绝列出存档");
    bool rejected = false;
    try {
        manager.save_snapshot("slot", {make_full_state(), {}}, ai::level_preset());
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

void check_custom_opponents() {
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
        const auto id = manager.save_snapshot("自定义", {state, {99, 2}}, config);
        const auto saved = manager.load_game(id);
        expect(saved && saved->game.seed() == 99 && saved->game.roll_count() == 2 &&
                   same_state(saved->game.get_state(), state),
               "自定义对手连同局面和骰序一起恢复");
        if (!saved) {
            continue;
        }
        const auto& actual = saved->opponent;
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

void check_preset_opponents() {
    storage::SaveManager manager(":memory:");
    const auto full = make_full_state();
    constexpr core::RngState kRng{7, 3};
    for (const auto& preset : ai::kLevelPresets) {
        manager.save_snapshot(std::string(preset.name), {full, kRng}, preset.config);
    }
    const auto entries = manager.list_saves();
    for (const auto& preset : ai::kLevelPresets) {
        const auto entry = std::find_if(entries.begin(), entries.end(),
                                        [&](const auto& item) { return item.name == preset.name; });
        if (entry == entries.end()) {
            expect(false, "列表能找到每套预设");
            continue;
        }
        const auto saved = manager.load_game(entry->id);
        expect(saved && ai::same_strategy(saved->opponent, preset.config) &&
                   same_state(saved->game.get_state(), full),
               "每套预设都按实际参数保存并恢复局面");
        expect(saved && saved->game.seed() == kRng.seed && saved->game.roll_count() == kRng.rolls,
               "随机种子和已掷次数一起恢复");
    }
}

void check_rejected_writes(storage::SaveManager& manager, std::int64_t over_id,
                           const core::GameState& game_over) {
    const auto layout = make_layout_state();
    auto invalid = make_full_state();
    invalid.player1_side = core::Side::None;
    bool save_threw = false;
    try {
        manager.save_snapshot("非法局面", {invalid, {}}, ai::level_preset());
    } catch (const std::invalid_argument&) {
        save_threw = true;
    }
    expect(save_threw, "save_snapshot 拒绝语义非法的局面");

    // 布阵阶段没有可恢复的 UI 流程，必须在写库前拒绝。
    bool layout_save_threw = false;
    try {
        manager.save_snapshot("布阵阶段", {layout, {}}, ai::level_preset(ai::Level::Search));
    } catch (const std::invalid_argument&) {
        layout_save_threw = true;
    }
    expect(layout_save_threw, "save_snapshot 拒绝布阵阶段局面");

    // 配置现在可以直接传入存档接口，写库前必须拒绝坏参数。
    const auto reject = [&](const ai::PlayerConfig& config, const char* reason) {
        try {
            manager.save_snapshot("终局", {make_full_state(), {1, 1}}, config);
            expect(false, reason);
        } catch (const std::invalid_argument&) {
            expect(true, reason);
        }
    };
    reject(ai::PlayerConfig{static_cast<ai::SearchKind>(99)}, "拒绝未知算法");
    ai::PlayerConfig mcts{ai::SearchKind::Mcts};
    mcts.mcts.playouts = ai::kMaxMctsPlayouts + 1;
    reject(mcts, "拒绝超出上限的模拟次数");
    ai::PlayerConfig search;
    search.weights_path = "unexpected.bin";
    reject(search, "竞速评估不能夹带权重路径");
    search.eval = ai::EvalKind::Ntuple;
    search.weights_path = "a\nb";
    reject(search, "权重路径不能跨行");
    search.weights_path = std::string("a\0b", 3);
    reject(search, "权重路径不能含空字符");
    const auto preserved = manager.load_game(over_id);
    expect(preserved && same_state(preserved->game.get_state(), game_over) &&
               ai::same_strategy(preserved->opponent, ai::level_preset()) &&
               preserved->game.seed() == 0,
           "非法配置不覆盖已有槽位");

    expect(manager.list_saves().size() == 2, "被拒绝的保存不新增槽位");
}

std::int64_t check_write_and_overwrite() {
    storage::SaveManager manager(kDbPath);

    const auto full = make_full_state();
    const auto game_over = make_game_over_state();

    const auto full_id =
        manager.save_snapshot("完整对局", {full, {}}, ai::PlayerConfig{ai::SearchKind::Random});
    const auto over_id = manager.save_snapshot("终局", {game_over, {}}, ai::level_preset());

    // 两种可恢复阶段各自完整往返，棋盘每一格与可选骰子都要一致。
    const auto full_saved = manager.load_game(full_id);
    expect(full_saved.has_value(), "完整存档可读");
    expect(full_saved && same_state(full_saved->game.get_state(), full),
           "完整存档的棋盘与骰子逐格往返");
    expect(full_saved && full_saved->opponent.search == ai::SearchKind::Random,
           "完整存档恢复随机对手");

    const auto over_saved = manager.load_game(over_id);
    expect(over_saved && same_state(over_saved->game.get_state(), game_over),
           "终局存档往返胜者与空骰子");
    expect(over_saved && ai::same_strategy(over_saved->opponent, ai::level_preset()),
           "终局存档恢复默认档");

    // 同名保存必须覆盖旧局面，而不是新增一行或保留旧数据。
    manager.save_snapshot("完整对局", {game_over, {}}, ai::level_preset(ai::Level::Search));
    const auto overwritten = manager.load_game(full_id);
    expect(overwritten && same_state(overwritten->game.get_state(), game_over),
           "同名存档覆盖旧局面");
    expect(overwritten &&
               ai::same_strategy(overwritten->opponent, ai::level_preset(ai::Level::Search)),
           "覆盖同名存档同时更新对手");

    // 列表应恰好有两个槽位；同名覆盖不能产生重复项。
    const auto entries = manager.list_saves();
    expect(entries.size() == 2, "list_saves 恰好返回两个槽位");
    expect(std::any_of(
               entries.begin(), entries.end(),
               [&](const auto& entry) { return entry.id == full_id && entry.name == "完整对局"; }),
           "覆盖后的槽位保留原 ID 和名称");
    expect(
        std::any_of(entries.begin(), entries.end(),
                    [&](const auto& entry) { return entry.id == over_id && entry.name == "终局"; }),
        "列表包含终局槽位");

    // 不存在的槽位返回空 optional，而不是抛异常。
    expect(!manager.load_game(over_id + 1).has_value(), "不存在的槽位返回 nullopt");
    check_rejected_writes(manager, over_id, game_over);
    return full_id;
}

void check_database_persistence() {
    const test_support::TestDirectory sandbox;
    const auto id = check_write_and_overwrite();

    // 写入连接已随函数返回而关闭。
    storage::SaveManager reopened(kDbPath);
    const auto game_over = make_game_over_state();
    const auto saved = reopened.load_game(id);
    expect(saved && same_state(saved->game.get_state(), game_over), "重开数据库后局面仍在");
    expect(saved && ai::same_strategy(saved->opponent, ai::level_preset(ai::Level::Search)),
           "重开数据库后对手配置仍在");
}

void check_old_save_format() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager writer(kDbPath);
    const auto id = writer.save_snapshot("slot", {make_full_state(), {}}, ai::level_preset());

    // 表结构相同、局面可读时，也必须先核对存档格式。
    storage::Database db(kDbPath);
    storage::Statement(db, "PRAGMA user_version = 2").step();
    storage::SaveManager reader(kDbPath);
    expect(load_throws(reader, id), "拒绝按新阶段编号读取旧格式存档");
    storage::Statement version(db, "PRAGMA user_version");
    expect(version.step() && version.column_int(0) == 2, "保留旧库的格式标记");
}

void check_invalid_schemas() {
    // 缺时间列会导致存档列表无法排序。非唯一的槽位名会使同名覆盖失效。
    for (const char* columns :
         {"name TEXT PRIMARY KEY, data TEXT", "name TEXT, data TEXT, timestamp DATETIME",
          "name TEXT, data TEXT, timestamp DATETIME, PRIMARY KEY(name, data)"}) {
        check_invalid_schema(columns);
    }
}

void check_save_order() {
    const test_support::TestDirectory sandbox;
    // 同一秒保存多个槽位时，名称必须作为稳定的次级排序键。
    {
        storage::SaveManager manager(kSortDbPath);
        const auto state = make_full_state();
        manager.save_snapshot("beta", {state, {}}, ai::level_preset());
        manager.save_snapshot("alpha", {state, {}}, ai::level_preset());
    }
    {
        storage::Database db(kSortDbPath);
        storage::Statement stmt(db, "UPDATE saves SET timestamp = '2026-01-01 00:00:00';");
        stmt.step();
    }
    {
        storage::SaveManager manager(kSortDbPath);
        const auto entries = manager.list_saves();
        expect(entries.size() == 2 && entries[0].name == "alpha" && entries[1].name == "beta" &&
                   entries[0].id > entries[1].id,
               "同一秒的存档按名称排序");
    }
}

}  // namespace

int main() {
    check_custom_opponents();
    check_preset_opponents();
    check_database_persistence();
    check_old_save_format();
    check_invalid_schemas();
    check_save_order();
    return test_support::finish();
}
