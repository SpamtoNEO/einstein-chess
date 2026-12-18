/// @file src/ui/cli/save_menu.cpp
/// @brief 列出存档并处理读取、改名和删除。

#include "save_menu.h"

#include <cstddef>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <vector>

#include "menu_input.h"
#include "ui/move_text.h"

namespace cli {
namespace {

void rename_slot(storage::SaveManager& manager, const std::string& name) {
    std::cout << "将“" << name << "”改为（回车取消）：";
    std::string next;
    if (std::getline(std::cin, next) && !next.empty()) {
        const auto target = storage::normalize_save_name(next);
        manager.rename_save(name, target);
        std::cout << "已重命名为“" << target << "”。\n";
    } else {
        std::cout << "已取消重命名。\n";
    }
}

void delete_slot(storage::SaveManager& manager, const std::string& name) {
    std::cout << "删除“" << name << "”及全部走子记录？输入 yes 确认，其余输入取消：";
    std::string answer;
    if (std::getline(std::cin, answer) && answer == "yes") {
        manager.delete_save(name);
        std::cout << "已删除“" << name << "”。\n";
    } else {
        std::cout << "已取消删除。\n";
    }
}

}  // namespace

std::optional<std::string> choose_save(storage::SaveManager& manager) {
    while (std::cin) {
        std::vector<std::string> saves;
        try {
            saves = manager.list_saves();
        } catch (const std::exception& error) {
            std::cout << "读取存档列表失败: " << error.what() << "\n\n";
            return std::nullopt;
        }
        if (saves.empty()) {
            std::cout << "没有找到任何存档\n";
            return std::nullopt;
        }
        std::cout << "【可用存档】\n";
        for (std::size_t i = 0; i < saves.size(); ++i) {
            std::cout << i + 1 << ". " << saves[i] << '\n';
        }
        std::cout << "输入编号读取，rename 编号 改名，delete 编号 删除，back 返回：";
        std::string line;
        if (!std::getline(std::cin, line) || line == "back") {
            return std::nullopt;
        }
        const auto space = line.find(' ');
        const std::string_view input(line);
        const auto command = input.substr(0, space);
        const bool rename = command == "rename";
        const bool remove = command == "delete";
        const auto number =
            (rename || remove) && space != std::string::npos ? input.substr(space + 1) : input;
        const auto index = menu_number(number, static_cast<int>(saves.size()));
        if (!index) {
            std::cout << "无效的选择。\n";
            continue;
        }
        const auto& name = saves[static_cast<std::size_t>(*index - 1)];
        try {
            if (rename) {
                rename_slot(manager, name);
            } else if (remove) {
                delete_slot(manager, name);
            } else {
                return name;
            }
        } catch (const std::exception& error) {
            std::cout << "操作失败: " << error.what() << '\n';
        }
    }
    return std::nullopt;
}

bool confirm_weights(ai::PlayerConfig& opponent) {
    if (opponent.weights_path.empty()) {
        return true;
    }
    std::cout << "存档指定的 n-tuple 权重文件：" << opponent.weights_path
              << "\n输入 yes 使用该文件，change 更换文件，其余输入取消读档：";
    std::string answer;
    if (!std::getline(std::cin, answer)) {
        return false;
    }
    if (answer == "change") {
        std::cout << "新权重文件路径（回车取消读档）：";
        std::string path;
        if (!std::getline(std::cin, path) || path.empty()) {
            return false;
        }
        opponent.weights_path = std::filesystem::absolute(std::filesystem::u8path(path)).u8string();
        return true;
    }
    return answer == "yes";
}

void print_history(const core::Game& game) {
    if (game.history().empty()) {
        return;
    }
    std::cout << "【对局记录】\n";
    std::size_t ply = 0;
    for (const auto& record : game.history()) {
        std::cout << ++ply << ". 骰点 " << record.dice << "  "
                  << ui::move_text(record, game.get_state().player1_side) << '\n';
    }
    std::cout << '\n';
}

}  // namespace cli
