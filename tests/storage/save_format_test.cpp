/// @file tests/storage/save_format_test.cpp
/// @brief 用独立写入的三行文本检查读档边界，避免写入端与读取端犯相同的错。

#include <stdexcept>
#include <string>

#include "core/game.h"
#include "storage/save_manager.h"
#include "storage/sqlite_wrapper.h"
#include "test_directory.h"
#include "test_support.h"

using test_support::expect;

namespace {

// 红方已掷出 1，双方各一子。尾部两个字段是种子和掷骰次数。
const std::string kHeader = "1 1 2 1 0 1 1 42 3\n";
const std::string kBoard = "1 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 -1\n";
const std::string kOpponent = "search race 1 4 2 450 0\n";
const std::string kBody = kBoard + kOpponent;

// 直接写入原始文本，读取时才走正式存档接口。
class SaveFile {
public:
    void write(const std::string& data) {
        storage::Statement stmt(db_,
                                "INSERT OR REPLACE INTO saves (name, data) VALUES ('slot', ?);");
        stmt.bind(1, data);
        stmt.step();
    }

    auto load() {
        return manager_.load_game("slot");
    }

    void expect_rejected(const char* reason, const std::string& data) {
        write(data);
        try {
            [[maybe_unused]] const auto result = load();
            expect(false, reason);
        } catch (const std::runtime_error&) {
            expect(true, reason);
        }
    }

private:
    storage::SaveManager manager_{"format.db"};
    storage::Database db_{"format.db"};
};

void check_valid_saves(SaveFile& file) {
    file.write(kHeader + kBody);
    const auto saved = file.load();
    expect(saved && saved->state.current_dice == 1 &&
               saved->opponent.search == ai::SearchKind::Expectiminimax &&
               saved->opponent.expectiminimax.max_depth == 4 &&
               saved->opponent.expectiminimax.min_depth == 2 &&
               saved->opponent.expectiminimax.node_budget == 450 && saved->rng.seed == 42 &&
               saved->rng.rolls == 3,
           "正常样本能按存档字段顺序读回");

    // 同样是红方行棋，发起方改成蓝方后，存档应记录另一方思考。
    file.write("2 1 3 1 0 1 1 42 3\n" + kBody);
    const auto other = file.load();
    expect(other && other->state.phase == core::Phase::Thinking &&
               other->state.current_side == core::Side::Red &&
               other->state.player1_side == core::Side::Blue && other->state.phase_code() == 3,
           "读入另一方思考编码后保留发起方与行棋方");
}

void check_invalid_state(SaveFile& file) {
    file.expect_rejected("思考阶段缺少骰子", "1 1 2 -1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("掷骰阶段已有骰点", "1 1 1 1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("轮到发起方却写成另一方思考", "1 1 3 1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("轮到另一方却写成发起方思考", "2 1 2 1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("当前方缺失", "1 0 2 1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("对局开始后仍有一方未就绪", "1 1 2 1 0 1 0 42 3\n" + kBody);
    file.expect_rejected("骰子越界", "1 1 2 7 0 1 1 42 3\n" + kBody);
    file.expect_rejected("元数据溢出", "99999999999999999999 1 2 1 0 1 1 42 3\n" + kBody);

    // 每个越界值截断到 8 位后都能冒充合法字段。
    file.expect_rejected("先手方越界", "257 1 2 1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("当前方越界", "1 257 2 1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("阶段越界", "1 1 258 1 0 1 1 42 3\n" + kBody);
    file.expect_rejected("胜者越界", "1 1 2 1 256 1 1 42 3\n" + kBody);
}

void check_game_boundaries(SaveFile& file) {
    const std::string won = "0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  -1 0 0 0 1\n";
    file.write("1 0 4 -1 1 1 1 42 3\n" + won + kOpponent);
    expect(file.load().has_value(), "红方占角的终局可读");
    file.expect_rejected("终局无胜者", "1 0 4 -1 0 1 1 42 3\n" + won + kOpponent);
    file.expect_rejected(
        "布阵阶段不可续局",
        "1 0 0 -1 0 0 0 42 3\n0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0\n" + kOpponent);
}

void check_opponent_and_rng(SaveFile& file) {
    const std::string prefix = "1 1 2 1 0 1 1 ";
    file.expect_rejected("缺少种子和掷骰次数", prefix + "\n" + kBody);
    file.expect_rejected("缺少掷骰次数", prefix + "42\n" + kBody);
    file.expect_rejected("头部拒绝多余编号", prefix + "1 42 3\n" + kBody);
    const auto position = kHeader + kBoard;
    file.expect_rejected("缺少对手参数行", position);
    file.expect_rejected("缺少搜索参数", position + "search race 1 5 1 0\n");
    file.expect_rejected("未知算法", position + "invalid\n");
    file.expect_rejected("未知评估", position + "graph unknown 0 10\n");
    file.expect_rejected("基线算法多余字段", position + "random 1\n");
    file.expect_rejected("四子表开关越界", position + "graph race 2 50\n");
    file.expect_rejected("图节点数越界", position + "graph race 0 2000001\n");
    file.expect_rejected("逐层加深没有停止条件", position + "search race 1 0 1 0 0\n");
    file.expect_rejected("起始深度超过上限", position + "search race 1 3 4 0 800\n");
    file.expect_rejected("阈值不能溢出", position + "search race 1 0 1 4294967297 0\n");
    file.expect_rejected("非法模拟次数", position + "mcts race 0 0 0 1.5\n");
    file.expect_rejected("模拟次数超出上限", position + "mcts race 0 1000001 0 1.5\n");
    file.expect_rejected("补搜深度越界", position + "mcts race 0 1 9 1.5\n");
    file.expect_rejected("探索系数非有限数", position + "mcts race 1 100 3 inf\n");
    file.expect_rejected("探索系数尾随垃圾", position + "mcts race 0 7 3 0.2x\n");
    file.expect_rejected("权重路径引号缺失", position + "graph ntuple 1 50 data.bin\n");
    file.expect_rejected("权重路径引号未闭合", position + "graph ntuple 1 50 \"a b\n");
    file.expect_rejected("额外配置行", position + "greedy\ndefense\n");
    file.expect_rejected("种子负数零", prefix + "-0 3\n" + kBody);
    file.expect_rejected("种子溢出", prefix + "4294967296 3\n" + kBody);
    file.expect_rejected("掷骰次数超限",
                         prefix + "42 " + std::to_string(core::kMaxRollCount + 1) + "\n" + kBody);
    file.expect_rejected("掷骰次数含杂字符", prefix + "42 3abc\n" + kBody);
}

void check_board_data(SaveFile& file) {
    file.expect_rejected("棋盘行缺失", kHeader);
    file.expect_rejected("棋盘残缺", kHeader + "1 0\n" + kOpponent);
    file.expect_rejected("棋盘多出一格",
                         kHeader + kBoard.substr(0, kBoard.size() - 1) + " 0\n" + kOpponent);
    file.expect_rejected("对手参数行后多出内容", kHeader + kBody + "0\n");
    file.expect_rejected("格子溢出",
                         kHeader + "99999999999999999999" + kBoard.substr(1) + kOpponent);
    file.expect_rejected("格子负数零", kHeader + "1 -0" + kBoard.substr(3) + kOpponent);
}

}  // namespace

int main() {
    const test_support::TestDirectory sandbox;
    SaveFile file;
    check_valid_saves(file);
    check_invalid_state(file);
    check_game_boundaries(file);
    check_opponent_and_rng(file);
    check_board_data(file);
    return test_support::finish();
}
