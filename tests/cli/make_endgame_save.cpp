/// @file tests/cli/make_endgame_save.cpp
/// @brief 造一份「红方一步获胜」或「电脑一步获胜」的存档，供 CLI 终局用例读取。
///
/// 默认模式：红方 1 号在 (3,4)，蓝方 1 号在 (4,0)，红方掷出 1 点，从 (3,4)
/// 走到 (4,4) 即占角获胜。
///
/// `ai-win` 模式：人类执蓝，轮到红方电脑；红方只有 1 号在 (4,3)，任意骰点都会
/// 选到它，向右走一步即占角。用于验证「电脑一手终结对局后 stdin 结束」仍会展示
/// 终局结果。
///
/// 局面走 `SaveManager::save_game`，会经过 `core::validate_state` 校验，因此不会
/// 写出靠手工拼字符串凑出来的非法数据。

#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "ai/ai.h"
#include "core/board.h"
#include "core/game_state.h"
#include "core/types.h"
#include "storage/save_manager.h"

int main(int argc, char* argv[]) {
    const bool ai_win = argc == 3 && std::string_view(argv[2]) == "ai-win";
    if (argc != 2 && !ai_win) {
        std::cerr << "用法: make_endgame_save <存档库路径> [ai-win]\n";
        return 2;
    }

    try {
        if (std::filesystem::exists(std::filesystem::u8path(argv[1]))) {
            std::cerr << "测试存档路径已存在，拒绝覆盖\n";
            return 1;
        }
        storage::SaveManager manager(argv[1]);
        core::GameState state;

        if (ai_win) {
            // 人类执蓝：读档后 current_side 是红方，CLI 会直接进入 AI 回合。
            state.board.at({4, 3}) = {core::Side::Red, 1};
            state.board.at({4, 0}) = {core::Side::Blue, 1};
            state.player1_side = core::Side::Blue;
            state.current_side = core::Side::Red;
            state.phase = core::Phase::ThrowingDice;
            state.current_dice = std::nullopt;
        } else {
            state.board.at({3, 4}) = {core::Side::Red, 1};
            state.board.at({4, 0}) = {core::Side::Blue, 1};
            state.player1_side = core::Side::Red;
            state.current_side = core::Side::Red;
            state.phase = core::Phase::Thinking;
            state.current_dice = 1;
        }
        state.player1_ready = true;
        state.player2_ready = true;

        // 对手配置与随机流都写进存档：读档后 CLI 会按存档恢复，不依赖命令行参数。
        manager.save_game(ai_win ? "ai_endgame" : "endgame", state,
                          ai::PlayerConfig{ai::SearchKind::Random}, core::RngState{42u, 0u});
        std::cout << (ai_win ? "已写入电脑终局存档: " : "已写入终局存档: ") << argv[1] << "\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "写入终局存档失败: " << error.what() << "\n";
        return 1;
    }
}
