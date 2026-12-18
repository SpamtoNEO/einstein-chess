/// @file src/ui/cli/main_cli.cpp
/// @brief 命令行对局：选对手、选色、布阵、掷骰与走子。
///
/// 对手由 ai 模块扮演，存档经 `storage::SaveManager` 写入 SQLite；人类回合内
/// 输入 help 查看走法、save 存档、exit 返回主菜单。`--seed` 同时固定骰子与 AI 的随机源，
/// 便于复现同一局；`--db` 指定存档库。所有输入都按整行读取再自行解析，避免
/// `operator>>` 在输入缓冲区留下换行残渣。

#include <cstddef>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "ai/ai.h"
#include "ai/opponent.h"
#include "cli_options.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "menu_input.h"
#include "opponent_menu.h"
#include "parse/integer.h"
#include "storage/save_manager.h"
#include "ui/play_guide.h"

namespace {

void print_turn_help() {
    std::cout << "\n【走棋规则】\n"
              << ui::guide::kGoal << '\n'
              << ui::guide::kDirections << '\n'
              << ui::guide::kSelection << '\n'
              << ui::guide::kExample << '\n'
              << ui::guide::kCapture << "\n\n"
              << "【你的回合】\n"
              << "回车掷骰，再输入「起点行 起点列 终点行 终点列」。行列都从 0 到 4。\n"
              << "例如 0 2 1 2 表示从 (0,2) 向下走到 (1,2)。电脑走完后按回车继续。\n"
              << "等待掷骰或走子时都可以输入以下命令。\n"
              << "  help   查看走法，保留当前骰点\n"
              << "  save   保存对局，名称留空用 autosave，同名直接覆盖\n"
              << "  exit   返回主菜单，离开前请自行保存\n\n";
}

void print_help() {
    std::cout << "einstein_cli [--db <路径>] [--seed <整数>]\n"
              << "  -h, --help    显示帮助并退出\n"
              << "  --db <路径>   指定存档库，默认使用当前目录下的 " << storage::kDefaultDbPath
              << '\n'
              << "  --seed <整数> 固定新局骰序，接受 32 位无符号整数，如 --seed 42。\n"
              << "                启用限时搜索时，电脑的走法仍可能变化。\n\n"
              << "【开始游戏】\n"
              << "主菜单输入 1 开新局，2 读档，3 退出，help 查看帮助。\n"
              << "先选对手，再选颜色。回车选默认对手，自定义时输入 back 可返回。\n"
              << "布阵时输入 1 到 6 各一次，例如 1 2 3 4 5 6。红方从左上角向右逐行摆，\n"
              << "蓝方从右下角向左逐行摆。棋盘上 R 表示红方，B 表示蓝方，点表示空格。\n";
    print_turn_help();
}

// 读取一整行输入。stdin 到达 EOF（管道读完、Ctrl+D / Ctrl+Z）时返回 false：
// 调用方必须立刻退出，否则 getline 会持续失败、外层循环拿着空串空转成死循环。
bool read_line(std::string& line) {
    return static_cast<bool>(std::getline(std::cin, line));
}

// 直接回车使用 autosave，局面、对手配置和随机流一起写入。返回 false 表示输入结束。
bool save(storage::SaveManager& save_manager, const core::GameState& state,
          const ai::PlayerConfig& opponent, core::RngState rng) {
    std::cout << "请输入存档名 (直接回车默认名为 autosave) : ";
    std::string save_name;
    if (!read_line(save_name)) {
        return false;
    }
    if (save_name.empty()) {
        save_name = "autosave";
    }
    // 同名槽位会被覆盖（见 SaveManager::save_game）。写库失败不应该终止进程，
    // 打印原因后继续对局，由玩家决定是否重试。
    try {
        save_manager.save_game(save_name, state, opponent, rng);
        std::cout << "存档成功\n";
    } catch (const std::exception& e) {
        std::cout << "存档失败: " << e.what() << "\n";
    }
    return true;
}

// 单局主循环，直到 phase 进入 GameOver 才返回。人类回合先掷骰再输入走法，
// 输错不消耗回合；AI 回合自动掷骰并走一步。对手配置整局不变。
void game_loop(core::Game& game, storage::SaveManager& save_manager,
               const ai::PlayerConfig& opponent) {
    // 种子固定骰序，限时搜索还能算完几层则取决于当时的机器负载。
    std::cout << "本局随机种子: " << game.seed() << "（可用 --seed " << game.seed()
              << " 复现骰序）\n\n";
    if (opponent.search == ai::SearchKind::Expectiminimax &&
        opponent.expectiminimax.time_budget_ms > 0) {
        std::cout << "本局已启用限时搜索，读档后电脑的走法可能改变。\n";
    }

    // 引用跟随 Game 更新，掷骰和落子后读到的都是最新局面。
    const core::GameState& state = game.get_state();
    while (state.phase != core::Phase::GameOver) {
        // 每轮开头重绘棋盘：玩家能直接看到上一手（或读档）后的局面。
        std::cout << "【当前棋盘】\n";
        std::cout << state.board.to_string() << "\n";

        // 人类玩家是发起方，可以执红也可以执蓝。
        if (state.current_side == state.player1_side) {
            if (state.phase == core::Phase::ThrowingDice) {
                // 人类回合开始：先等一次回车再掷骰；这里同时兼作 save / exit 入口。
                std::cout << "轮到你了，按回车掷骰子…";
                std::string pause;
                if (!read_line(pause)) {
                    std::cout << "\n输入已结束，本局结束。\n";
                    return;
                }

                if (pause == "help") {
                    print_turn_help();
                    continue;
                }
                if (pause == "save") {
                    if (!save(save_manager, state, opponent, game.rng_state())) {
                        return;
                    }
                    // 回到循环开头重新提示掷骰。
                    continue;
                } else if (pause == "exit") {
                    // 放弃本局，回到主菜单。
                    return;
                }

                try {
                    game.roll_dice();
                } catch (const std::exception& e) {
                    // 正常流程不应走到这里；一旦阶段/行棋方异常，继续同一局只会
                    // 反复失败，因此直接中止本局回主菜单，让玩家重新开局或读档。
                    std::cout << "掷骰失败: " << e.what() << "\n";
                    std::cout << "本局已中止，返回主菜单。\n";
                    return;
                }
            }
            // 读档时可能已经掷过骰子，沿用存档中的点数。
            if (state.current_dice) {
                std::cout << "你掷出了: " << *state.current_dice << "\n";
            }
            // 输入走法。合法性（边界、方向、归属、骰子限制）全部交给
            // Game::make_move → rules，失败只打印原因，不改状态也不换手。
            const auto selectable = core::rules::get_selectable_ids(state.rules_view());
            while (true) {
                std::cout << "可选棋子编号: ";
                for (int id : selectable) {
                    std::cout << id << " ";
                }
                std::cout << "\n请输入起点和终点 (如 0 2 1 2): ";

                std::string move_input;
                if (!read_line(move_input)) {
                    std::cout << "\n输入已结束，本局结束。\n";
                    return;
                }

                if (move_input == "help") {
                    print_turn_help();
                    continue;
                }
                if (move_input == "save") {
                    if (!save(save_manager, state, opponent, game.rng_state())) {
                        return;
                    }
                    continue;
                } else if (move_input == "exit") {
                    return;
                }

                // 先整行解析出 4 个整数；必须恰好 4 个，多余 token 也视为格式错误。
                const auto move_values = parse::integers<4>(move_input);
                if (!move_values) {
                    std::cout << "命令不合法\n\n";
                    continue;
                }
                const auto [from_x, from_y, to_x, to_y] = *move_values;
                try {
                    game.make_move(
                        {static_cast<std::size_t>(from_x), static_cast<std::size_t>(from_y)},
                        {static_cast<std::size_t>(to_x), static_cast<std::size_t>(to_y)});
                } catch (const std::exception& e) {
                    std::cout << "移动失败: " << e.what() << "\n\n";
                    continue;
                }
                // 走子成功，结束输入循环。
                break;
            }
        } else {
            // AI 回合：掷骰、搜索、落子都在同一段异常边界内。任何一步失败都中止
            // 本局回主菜单，避免在可疑状态上继续操作；Game 的失败路径保证原状态
            // 不被部分修改。
            try {
                // 补上掷骰这一步，与人类回合保持相同的阶段流转。
                if (state.phase == core::Phase::ThrowingDice) {
                    game.roll_dice();
                }

                // 落子会清空骰点，先留一份用于显示。
                const int ai_dice = state.current_dice.value_or(0);

                const core::Move move = ai::decide_move(state, opponent);
                game.make_move(move.from, move.to);

                std::cout << "电脑掷出了: " << ai_dice << "，从 (" << move.from.x << ","
                          << move.from.y << ") 走到了 (" << move.to.x << "," << move.to.y << ")\n";
            } catch (const std::exception& e) {
                std::cout << "电脑回合失败: " << e.what() << "\n";
                std::cout << "本局已中止，返回主菜单。\n";
                return;
            }

            // 停一下，让玩家看清 AI 这一手再进入下一轮；若这一手已经分出胜负，
            // 直接交给循环外的终局展示，省掉这次回车。
            if (state.phase == core::Phase::GameOver) {
                break;
            }

            std::cout << "按回车继续…";
            std::string pause;
            if (!read_line(pause)) {
                std::cout << "\n输入已结束，本局结束。\n";
                return;
            }
        }
    }

    // 对局结束：展示终局棋盘与获胜方，等回车后由调用方回主菜单。
    std::cout << "【游戏已结束】\n";
    std::cout << state.board.to_string() << "\n";
    std::cout << core::side_name(state.winner) << " 获胜\n";
    std::cout << "按回车返回主菜单…";
    std::string pause;
    // 忽略返回值：EOF 时直接返回主菜单，不会卡住。
    read_line(pause);
}

}  // namespace

int main(int argc, char* argv[]) {
    cli::setup_console();
    std::cout << "=== 爱因斯坦棋 (CLI) ===\n";

    const auto options = cli::parse_options(argc, argv);
    if (!options) {
        return 2;
    }
    if (options->help) {
        print_help();
        return 0;
    }

    // 相对路径跟随启动目录，打印绝对路径方便找到存档。
    const auto& db_path = options->db_path;
    std::string db_display;
    try {
        db_display = cli::absolute_db_path(db_path);
    } catch (const std::exception& e) {
        std::cerr << "无法解析存档路径 " << db_path << ": " << e.what() << "\n";
        return 1;
    }
    std::cout << "存档会保存在: " << db_display << "\n";

    // 打开存档库（文件不存在会自动创建）；打不开（工作目录不可写、
    // 路径被同名目录占用等）时打印指引并退出，而不是让异常穿出 main。
    std::unique_ptr<storage::SaveManager> save_manager;
    try {
        save_manager = std::make_unique<storage::SaveManager>(db_path);
    } catch (const std::exception& e) {
        std::cerr << "无法打开存档库 " << db_display << ": " << e.what() << "\n"
                  << "请确认存档位置可写；默认是当前工作目录，可用 --db 指定其他文件。\n";
        return 1;
    }

    // 主菜单循环：每轮处理一次选择。
    while (true) {
        std::cout << "1. 开始游戏\n";
        std::cout << "2. 读档\n";
        std::cout << "3. 退出\n";
        std::cout << "请选择 (输入 help 查看帮助): ";

        std::string choice_str;
        if (!read_line(choice_str)) {
            std::cout << "\n输入已结束，退出。\n";
            break;
        }

        if (choice_str == "help") {
            print_help();
            continue;
        }
        if (choice_str == "3") {
            std::cout << "感谢你的游玩\n";
            break;
        }

        // 每轮新建一个 Game 对象承载当前对局：
        // 无论走"读档"还是"新局"，后续逻辑都只操作这个实例。
        // 骰子与 AI 两个随机源必须同时按同一种子重置：只播种一个，另一侧仍会
        // 随上一局的状态漂移，同种子也就复现不出同一局。新局统一用 Game 的种子
        // 播种 AI，这样开局的同一条打印就能复现两侧。
        core::Game game = options->seed ? core::Game(*options->seed) : core::Game();
        ai::set_random_seed(game.seed());
        if (choice_str == "2") {
            // 列存档只依赖数据库；表结构损坏、被锁或 IO 失败都不应终止进程，
            // 打印原因后回到主菜单，玩家仍可开新局或退出。
            std::vector<std::string> saves;
            try {
                saves = save_manager->list_saves();
            } catch (const std::exception& e) {
                std::cout << "读取存档列表失败: " << e.what() << "\n\n";
                continue;
            }
            if (saves.empty()) {
                std::cout << "没有找到任何存档\n";
                continue;
            }

            std::cout << "【可用存档】\n";
            for (std::size_t i = 0; i < saves.size(); ++i) {
                std::cout << i + 1 << ". " << saves[i] << "\n";
            }
            std::cout << "请选择要读取的存档编号: ";

            // 展示编号从 1 开始、数组下标从 0 开始，读入后统一减 1。
            std::string save_id_str;
            if (!read_line(save_id_str)) {
                std::cout << "\n输入已结束，退出。\n";
                return 0;
            }
            const auto save_number = cli::menu_number(save_id_str, static_cast<int>(saves.size()));
            if (!save_number) {
                std::cout << "无效的选择。\n";
                continue;
            }

            // 读档失败（存档被改坏、字段不自洽等）只影响这一次读取：
            // 打印具体原因后回主菜单，不能把异常吞成一句"无效的选择"。
            try {
                const auto& slot = saves[static_cast<std::size_t>(*save_number - 1)];
                const auto saved = save_manager->load_game(slot);
                if (saved) {
                    if (saved->state.phase != core::Phase::GameOver) {
                        ai::prepare_opponent(saved->opponent);
                    }
                    game.load_game(saved->state);
                    // 随机流来自存档：只有还原种子与已掷次数，续玩才会走出与存档前
                    // 相同的骰序；AI 的随机源用同一个种子重新播种。
                    game.restore_rng_state(saved->rng);
                    ai::set_random_seed(saved->rng.seed);
                    std::cout << "已开始游戏 (电脑对手: " << ai::opponent_name(saved->opponent)
                              << "; 在你的回合输入 save 可以存档, 输入 exit 可以退出)\n\n";
                    game_loop(game, *save_manager, saved->opponent);
                } else {
                    std::cout << "该存档槽位没有数据。\n";
                }
            } catch (const std::exception& e) {
                std::cout << "读档失败: " << e.what() << "\n";
            }
            // 读档后（无论是否取到数据）都回主菜单，不落入新局流程。
            continue;
        }
        // 走到这里说明不是有效的读档请求：只有 "1" 视为开新局，
        // 其余输入（包括超出范围的存档编号）都按非法命令处理。
        if (choice_str != "1") {
            std::cout << "命令不合法\n\n";
            continue;
        }

        std::cout << "已开始游戏 (你的回合可输入 help 查看走法、save 存档、exit 返回主菜单)\n\n";

        const auto opponent = cli::choose_opponent();
        if (!opponent) {
            std::cout << "\n输入已结束，退出。\n";
            return 0;
        }
        std::cout << "电脑对手: " << ai::opponent_name(*opponent) << "\n\n";

        std::cout << "【选色阶段】\n";

        // player1 = 人类，player2 = AI；这一角色由 prepare_new_game 的参数
        // 固定下来，与红蓝无关。红色先手由 check_both_ready 保证。
        core::Side player1_side{core::Side::None};
        while (true) {
            std::cout << "请选择你方颜色 (1. 红色, 2. 蓝色；红色先手) : ";

            std::string color_str;
            if (!read_line(color_str)) {
                std::cout << "\n输入已结束，退出。\n";
                return 0;
            }

            if (color_str == "1") {
                player1_side = core::Side::Red;
                break;
            } else if (color_str == "2") {
                player1_side = core::Side::Blue;
                break;
            } else {
                std::cout << "命令不合法\n\n";
            }
        }

        std::cout << "你选择了" << core::side_name(player1_side) << "\n\n";
        game.prepare_new_game(player1_side);
        const core::Side player2_side = core::opposite_side(player1_side);

        // 人类手动布阵，电脑使用固定布阵。双方就绪后由红方先掷骰。
        std::cout << "【布阵阶段】\n";
        while (true) {
            std::cout << "请输入 " << core::side_name(player1_side)
                      << " 1~6 号棋子的排列 (例如 1 2 3 4 5 6) : \n";

            // 整行读入后按空白切出 6 个整数；必须恰好 6 个，
            // 不足或多出 token 都视为格式错误。
            std::string layout_input;
            if (!read_line(layout_input)) {
                std::cout << "\n输入已结束，退出。\n";
                return 0;
            }
            const auto player_layout = parse::integers<core::Board::kPiecesPerSide>(layout_input);
            if (!player_layout) {
                std::cout << "命令不合法\n\n";
                continue;
            }

            const core::Board::Layout ai_layout = ai::decide_layout();
            try {
                // 排列是否合法（1~6 各一个）由 Board::setup_custom 校验；
                // 抛异常时 Game 状态保持不变，可以放心重输。
                game.submit_layout(player1_side, *player_layout);
                game.submit_layout(player2_side, ai_layout);
            } catch (const std::exception& e) {
                std::cout << "布阵失败: " << e.what() << "\n\n";
                continue;
            }

            break;
        }

        std::cout << "【开始游戏】\n";
        game_loop(game, *save_manager, *opponent);
    }

    return 0;
}
