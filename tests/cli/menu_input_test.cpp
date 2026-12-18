/// @file tests/cli/menu_input_test.cpp
/// @brief 交互式命令行菜单编号解析的单元测试。
///
/// 菜单编号是界面语义（从 1 开始、不得越界），底层整数解析由 parse_integer
/// 覆盖；这里只验收"哪些输入能被当成一个菜单项"。

#include "ui/cli/menu_input.h"

#include <optional>

#include "test_support.h"

using test_support::expect;

namespace {

void test_menu_number() {
    const auto first = cli::menu_number("1", 3);
    expect(first.has_value() && *first == 1, "menu_number 接受 1");

    const auto second = cli::menu_number(" 2 ", 3);
    expect(second.has_value() && *second == 2, "menu_number 接受带空白的 2");

    expect(!cli::menu_number("0", 3).has_value(), "menu_number 拒绝 0");
    expect(!cli::menu_number("4", 3).has_value(), "menu_number 拒绝超过上限的编号");
    expect(!cli::menu_number("1abc", 3).has_value(), "menu_number 拒绝尾随字符");
    expect(!cli::menu_number("1 2", 3).has_value(), "menu_number 拒绝多余内容");
    expect(!cli::menu_number("", 3).has_value(), "menu_number 拒绝空串");
}

}  // namespace

int main() {
    test_menu_number();
    return test_support::finish();
}
