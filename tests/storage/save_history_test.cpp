/// @file tests/storage/save_history_test.cpp
/// @brief 存档跨手续玩、历史损坏、槽位管理和失败回滚。

#include <cstdint>
#include <stdexcept>
#include <string>

#include "ai/ai.h"
#include "core/game.h"
#include "core/rules.h"
#include "game_fixture.h"
#include "storage/save_manager.h"
#include "storage/sqlite_wrapper.h"
#include "test_directory.h"
#include "test_support.h"

using test_support::expect;
using test_support::same_state;

namespace {

constexpr const char* kPath = "history.db";

core::Game make_game(int turns) {
    core::Game game(0xffffffffU);
    game.prepare_new_game(core::Side::Blue);
    game.submit_layout(core::Side::Red, {1, 2, 3, 4, 5, 6});
    game.submit_layout(core::Side::Blue, {6, 5, 4, 3, 2, 1});
    for (int i = 0; i < turns; ++i) {
        game.roll_dice();
        const auto moves = core::rules::collect_legal_moves(game.get_state().rules_view());
        game.make_move(moves[0].from, moves[0].to);
    }
    return game;
}

template <typename Function>
bool failed(Function operation) {
    try {
        operation();
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

std::int64_t integer(storage::Database& db, const std::string& sql) {
    storage::Statement statement(db, sql);
    if (!statement.step()) {
        throw std::runtime_error("缺少测试数据");
    }
    return statement.column_int64(0);
}

void check_resume() {
    const test_support::TestDirectory sandbox;
    auto game = make_game(3);
    game.roll_dice();
    const auto config = ai::level_preset(ai::Level::Mcts);
    storage::SaveManager(kPath).save_game("开局", game, config);
    storage::SaveManager manager(kPath);
    auto loaded = manager.load_game("开局");
    expect(loaded && loaded->game.history().size() == 3 &&
               same_state(loaded->game.get_state(), game.get_state()) &&
               loaded->game.seed() == game.seed() && loaded->game.roll_count() == 4,
           "重新打开数据库能恢复待走骰点、历史和随机流");
    if (!loaded) {
        return;
    }
    const auto moves = core::rules::collect_legal_moves(game.get_state().rules_view());
    loaded->game.make_move(moves[0].from, moves[0].to);
    game.make_move(moves[0].from, moves[0].to);
    manager.save_game("续局", loaded->game, loaded->opponent);
    auto continued = manager.load_game("续局");
    if (!continued) {
        expect(false, "续局存档可读");
        return;
    }
    game.roll_dice();
    continued->game.roll_dice();
    expect(continued->game.history().size() == 4 &&
               same_state(continued->game.get_state(), game.get_state()) &&
               same_state(continued->game.start().state, game.start().state),
           "二次保存保留最初的起点，追加走子且不重复消耗骰点");

    manager.save_snapshot("现场", {game.get_state(), game.rng_state()}, config);
    auto scene = manager.load_game("现场");
    expect(scene && scene->game.history().empty() && !scene->game.pending_dice() &&
               same_state(scene->game.get_state(), game.get_state()),
           "现场从当前局面起记");
}

void check_management() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager manager(kPath);
    storage::Database db(kPath);
    const auto game = make_game(3);
    manager.save_game("甲", game, ai::level_preset());
    const auto id = integer(db, "SELECT id FROM saves WHERE name='甲'");
    manager.save_game("乙", game, ai::level_preset());
    expect(failed([&] { manager.rename_save("甲", "乙"); }), "重名不能覆盖别的存档");
    manager.rename_save("甲", "新名称");
    const auto renamed = manager.load_game("新名称");
    expect(renamed && renamed->game.history().size() == 3 && !manager.load_game("甲") &&
               integer(db, "SELECT id FROM saves WHERE name='新名称'") == id,
           "改名保留主键和全部历史");
    manager.save_game("新名称", make_game(1), ai::level_preset());
    expect(integer(db, "SELECT id FROM saves WHERE name='新名称'") == id &&
               integer(db, "SELECT count(*) FROM moves") == 4,
           "短局覆盖长局会清理旧尾部，保留 ID");
    manager.delete_save("新名称");
    expect(!manager.load_game("新名称") && manager.load_game("乙") &&
               integer(db, "SELECT count(*) FROM moves") == 3,
           "只级联删除选中的对局");
    expect(failed([&] { manager.delete_save("新名称"); }) &&
               failed([&] { manager.rename_save("新名称", "丙"); }),
           "失效名称不能操作其他对局");
    const auto last = integer(db, "SELECT max(id) FROM saves");
    manager.delete_save("乙");
    manager.save_game("丙", game, ai::level_preset());
    expect(integer(db, "SELECT id FROM saves") > last, "删除后不复用旧 ID");
}

void check_names() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager manager(kPath);
    const auto game = make_game(1);
    manager.save_game("　 中文 存档　 ", game, ai::level_preset());
    expect(manager.load_game("中文 存档").has_value(), "保存时去掉首尾空格，保留中间空格");
    for (const std::string name : {"　", "a\tb", "a\x1b", "a\x7f", "\xc0\xaf", "\xed\xa0\x80"}) {
        bool rejected = false;
        try {
            manager.save_game(name, game, ai::level_preset());
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        expect(rejected, "拒绝全空白、控制字符和无效 UTF-8");
    }
    const std::string full_name = std::string(60, 'x') + "🎲";
    expect(manager.try_create_save(full_name, game, ai::level_preset()),
           "四字节字符可以正好用完名称长度");
    expect(!manager.try_create_save(full_name, make_game(2), ai::level_preset()),
           "仅新建不会覆盖同名存档");
    const auto kept = manager.load_game(full_name);
    expect(kept && kept->game.history().size() == 1, "重名冲突不会写入任何新记录");
    try {
        manager.rename_save(full_name, full_name + "x");
        expect(false, "改名不能超过 64 字节");
    } catch (const std::invalid_argument&) {
        expect(manager.load_game(full_name).has_value(), "名称过长时旧存档原样保留");
    }
    manager.save_game("slot", game, ai::level_preset());
    manager.rename_save("slot", " 新名字　");
    expect(manager.load_game("新名字").has_value(), "改名和保存使用相同的空白规则");

    storage::Database db(kPath);
    storage::Statement(db, "UPDATE saves SET name='a'||char(27) WHERE name='新名字'").step();
    expect(failed([&] { [[maybe_unused]] const auto ignored = manager.list_saves(); }),
           "列表不会把坏档中的控制字符交给界面");
}

void check_corruption() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager manager(kPath);
    storage::Database db(kPath);
    auto game = make_game(3);
    game.roll_dice();
    const auto reject = [&](const std::string& sql) {
        manager.save_game("slot", game, ai::level_preset());
        storage::Statement(db, sql).step();
        expect(failed([&] { [[maybe_unused]] const auto ignored = manager.load_game("slot"); }),
               "拒绝损坏的存档 " + sql);
    };
    reject("DELETE FROM moves WHERE ply=2");
    reject("DELETE FROM moves WHERE ply=3");
    reject("UPDATE saves SET move_count=2");
    reject("UPDATE saves SET move_count=4294967299");
    reject("UPDATE moves SET dice=dice%6+1 WHERE ply=2");
    reject("UPDATE moves SET from_row=from_row+4294967296 WHERE ply=1");
    reject("UPDATE moves SET to_col=-1 WHERE ply=1");
    reject("UPDATE moves SET to_row=from_row, to_col=from_col WHERE ply=2");
    reject("UPDATE saves SET pending_dice=pending_dice%6+1");
    reject("UPDATE saves SET seed=4294967296");
    reject("UPDATE saves SET seed=-1");
    reject("UPDATE saves SET roll_count=-1");
    reject("UPDATE saves SET roll_count=" + std::to_string(core::kMaxRollCount + 1));
}

void check_rollback() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager manager(kPath);
    storage::Database db(kPath);
    const auto original = make_game(1);
    manager.save_game("slot", original, ai::level_preset());
    storage::Statement(db, R"(
        CREATE TRIGGER fail_second BEFORE INSERT ON moves WHEN NEW.ply=2
        BEGIN SELECT RAISE(ABORT, 'test'); END
    )")
        .step();
    expect(failed([&] {
               manager.save_game("slot", make_game(3), ai::level_preset(ai::Level::Graph));
           }),
           "第二手写入失败时向调用方报错");
    const auto saved = manager.load_game("slot");
    expect(saved && saved->game.history().size() == 1 &&
               same_state(saved->game.get_state(), original.get_state()) &&
               saved->opponent.search == ai::level_preset().search,
           "整笔回滚，旧对手与旧历史均保留");
}

}  // namespace

int main() {
    check_resume();
    check_management();
    check_names();
    check_corruption();
    check_rollback();
    return test_support::finish();
}
