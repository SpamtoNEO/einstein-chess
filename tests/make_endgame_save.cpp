/// @file tests/make_endgame_save.cpp
/// @brief 造一份「红方一步获胜」的存档，供 CLI 终局展示用例读取。
///
/// 只负责构造局面并写库：红方 1 号在 (3,4)，蓝方 1 号在 (4,0)，红方掷出 1 点，
/// 从 (3,4) 走到 (4,4) 即占角获胜。局面走 `SaveManager::save_game`，会经过
/// `core::validate_state` 校验，因此不会写出靠手工拼字符串凑出来的非法数据。

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "ai/ai.h"
#include "core/board.h"
#include "core/game_state.h"
#include "core/types.h"
#include "storage/save_manager.h"

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "用法: make_endgame_save <存档库路径>\n";
        return 2;
    }

    try {
        storage::SaveManager manager(argv[1]);
        core::GameState state;
        state.board.at({3, 4}) = {core::Side::Red, 1};
        state.board.at({4, 0}) = {core::Side::Blue, 1};
        state.player1_side = core::Side::Red;
        state.current_side = core::Side::Red;
        state.phase = core::Phase::Player1Thinking;
        state.current_dice = 1;
        state.player1_ready = true;
        state.player2_ready = true;

        // 档位与随机流都写进存档：读档后 CLI 会按存档恢复，不依赖命令行参数。
        manager.save_game("endgame", state, ai::Level::Random, core::RngState{42u, 0u});
        std::cout << "已写入终局存档: " << argv[1] << "\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "写入终局存档失败: " << error.what() << "\n";
        return 1;
    }
}
