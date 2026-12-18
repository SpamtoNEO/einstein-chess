/// @file tests/storage/save_format_test.cpp
/// @brief 用独立写入的两行文本检查读档边界，避免写入端与读取端犯相同的错。

#include <stdexcept>
#include <string>

#include "core/game.h"
#include "storage/save_manager.h"
#include "storage/sqlite_wrapper.h"
#include "test_directory.h"
#include "test_support.h"

using test_support::expect;

namespace {

void write_raw(storage::Database& db, const std::string& data) {
    storage::Statement stmt(db, "INSERT OR REPLACE INTO saves (name, data) VALUES ('slot', ?);");
    stmt.bind(1, data);
    stmt.step();
}

}  // namespace

int main() {
    const test_support::TestDirectory sandbox;
    storage::SaveManager manager("format.db");
    storage::Database db("format.db");

    // 红方已掷出 1，双方各一子。尾部三个字段依次是档位、种子和掷骰次数。
    const std::string header = "1 1 2 1 0 1 1 1 42 3\n";
    const std::string board = "1 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 -1\n";
    write_raw(db, header + board);
    const auto saved = manager.load_game("slot");
    expect(saved && saved->state.current_dice == 1 &&
               saved->opponent.level() == ai::Level::Search && saved->rng.seed == 42 &&
               saved->rng.rolls == 3,
           "正常样本能按存档字段顺序读回");

    // 同样是红方行棋，发起方改成蓝方后，存档应记录另一方思考。
    write_raw(db, "2 1 3 1 0 1 1 1 42 3\n" + board);
    const auto other = manager.load_game("slot");
    expect(other && other->state.phase == core::Phase::Thinking &&
               other->state.current_side == core::Side::Red &&
               other->state.player1_side == core::Side::Blue && other->state.phase_code() == 3,
           "读入另一方思考编码后保留发起方与行棋方");

    const auto reject = [&](const char* reason, const std::string& data) {
        write_raw(db, data);
        try {
            [[maybe_unused]] const auto result = manager.load_game("slot");
            expect(false, reason);
        } catch (const std::runtime_error&) {
            expect(true, reason);
        }
    };

    reject("思考阶段缺少骰子", "1 1 2 -1 0 1 1 1 42 3\n" + board);
    reject("掷骰阶段已有骰点", "1 1 1 1 0 1 1 1 42 3\n" + board);
    reject("轮到发起方却写成另一方思考", "1 1 3 1 0 1 1 1 42 3\n" + board);
    reject("轮到另一方却写成发起方思考", "2 1 2 1 0 1 1 1 42 3\n" + board);
    reject("当前方缺失", "1 0 2 1 0 1 1 1 42 3\n" + board);
    reject("对局开始后仍有一方未就绪", "1 1 2 1 0 1 0 1 42 3\n" + board);
    reject("骰子越界", "1 1 2 7 0 1 1 1 42 3\n" + board);
    reject("元数据溢出", "99999999999999999999 1 2 1 0 1 1 1 42 3\n" + board);

    // 每个越界值截断到 8 位后都能冒充合法字段。
    reject("先手方越界", "257 1 2 1 0 1 1 1 42 3\n" + board);
    reject("当前方越界", "1 257 2 1 0 1 1 1 42 3\n" + board);
    reject("阶段越界", "1 1 258 1 0 1 1 1 42 3\n" + board);
    reject("胜者越界", "1 1 2 1 256 1 1 1 42 3\n" + board);

    const std::string won = "0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  -1 0 0 0 1\n";
    write_raw(db, "1 0 4 -1 1 1 1 1 42 3\n" + won);
    expect(manager.load_game("slot").has_value(), "红方占角的终局可读");
    reject("终局无胜者", "1 0 4 -1 0 1 1 1 42 3\n" + won);
    reject("布阵阶段不可续局",
           "1 0 0 -1 0 0 0 1 42 3\n0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  0 0 0 0 0\n");

    const std::string prefix = "1 1 2 1 0 1 1 ";
    reject("缺少档位", prefix + "42 3\n" + board);
    reject("缺少种子", prefix + "1 3\n" + board);
    reject("缺少掷骰次数", prefix + "1 42\n" + board);
    reject("非法档位", prefix + "99 42 3\n" + board);
    const auto custom = prefix + "custom 42 3\n" + board;
    reject("自定义对手缺少参数行", custom);
    reject("未知算法", custom + "invalid\n");
    reject("未知评估", custom + "graph unknown 0 10\n");
    reject("预设后不能附加参数", header + board + "random\n");
    reject("基线算法多余字段", custom + "random 1\n");
    reject("四子表开关越界", custom + "graph race 2 50\n");
    reject("图节点数越界", custom + "graph race 0 2000001\n");
    reject("逐层加深没有停止条件", custom + "search race 1 0 1 0 0\n");
    reject("起始深度超过上限", custom + "search race 1 3 4 0 800\n");
    reject("阈值不能溢出", custom + "search race 1 0 1 4294967297 0\n");
    reject("非法模拟次数", custom + "mcts race 0 0 0 1.5\n");
    reject("补搜深度越界", custom + "mcts race 0 1 9 1.5\n");
    reject("探索系数非有限数", custom + "mcts race 1 100 3 inf\n");
    reject("探索系数尾随垃圾", custom + "mcts race 0 7 3 0.2x\n");
    reject("权重路径引号缺失", custom + "graph ntuple 1 50 data.bin\n");
    reject("权重路径引号未闭合", custom + "graph ntuple 1 50 \"a b\n");
    reject("额外配置行", custom + "greedy\ndefense\n");
    reject("档位非整数", prefix + "abc 42 3\n" + board);
    reject("越界档位不能窄化为合法值", prefix + "257 42 3\n" + board);
    reject("档位溢出", prefix + "2147483648 42 3\n" + board);
    reject("档位负数零", prefix + "-0 42 3\n" + board);
    reject("种子负数零", prefix + "1 -0 3\n" + board);
    reject("种子溢出", prefix + "1 4294967296 3\n" + board);
    reject("掷骰次数超限",
           prefix + "1 42 " + std::to_string(core::kMaxRollCount + 1) + "\n" + board);
    reject("掷骰次数含杂字符", prefix + "1 42 3abc\n" + board);

    reject("棋盘行缺失", header);
    reject("棋盘残缺", header + "1 0\n");
    reject("棋盘多出一格", header + board.substr(0, board.size() - 1) + " 0\n");
    reject("棋盘行后多出内容", header + board + "0\n");
    reject("格子溢出", header + "99999999999999999999" + board.substr(1));
    reject("格子负数零", header + "1 -0" + board.substr(3));

    return test_support::finish();
}
