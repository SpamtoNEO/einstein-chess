/// @file tests/cli/parse_integer_test.cpp
/// @brief `parse` 模块的单元测试：32 位无符号整数与定长整数数组的边界值。
///
/// 不启动任何进程，也不依赖 Qt/SQLite；交互流程由 cli_session 等脚本用例覆盖，
/// 这里盯住"什么算一次合法的解析"。

#include <array>
#include <limits>
#include <optional>
#include <string>

#include "parse/integer.h"
#include "test_support.h"

using test_support::expect;

namespace {

void test_uint32() {
    const auto zero = parse::uint32("0");
    expect(zero.has_value() && *zero == 0U, "uint32 接受 0");

    const auto normal = parse::uint32("42");
    expect(normal.has_value() && *normal == 42U, "uint32 接受 42");

    const auto maximum = parse::uint32(std::to_string(std::numeric_limits<unsigned int>::max()));
    expect(maximum.has_value() && *maximum == std::numeric_limits<unsigned int>::max(),
           "uint32 接受 unsigned int 最大值");

    expect(!parse::uint32("").has_value(), "uint32 拒绝空串");
    expect(!parse::uint32("-1").has_value(), "uint32 拒绝负号");
    expect(!parse::uint32("+1").has_value(), "uint32 拒绝正号");
    expect(!parse::uint32(" 1").has_value(), "uint32 拒绝前导空格");
    expect(!parse::uint32("1 ").has_value(), "uint32 拒绝尾随空格");
    expect(!parse::uint32("1abc").has_value(), "uint32 拒绝尾随字符");
    expect(!parse::uint32("abc").has_value(), "uint32 拒绝非数字");
    expect(!parse::uint32("0x10").has_value(), "uint32 拒绝十六进制前缀，种子只有十进制一种写法");

    const std::string too_large = std::to_string(
        static_cast<unsigned long long>(std::numeric_limits<unsigned int>::max()) + 1ULL);
    expect(!parse::uint32(too_large).has_value(), "uint32 拒绝超过 unsigned int 最大值的输入");
}

void test_integers_4() {
    const auto normal = parse::integers<4>("0 2 1 2");
    expect(normal.has_value(), "integers 接受 4 个整数");
    expect(
        normal && (*normal)[0] == 0 && (*normal)[1] == 2 && (*normal)[2] == 1 && (*normal)[3] == 2,
        "integers 返回 4 个值");

    expect(parse::integers<4>(" 0  2\t1 2 ").has_value(), "integers 接受多余空白");

    const auto negative = parse::integers<4>("-1 0 0 0");
    expect(negative.has_value() && (*negative)[0] == -1, "integers 把负坐标留给调用方拒绝");

    expect(!parse::integers<4>("0 2 1").has_value(), "integers 拒绝个数不足");
    expect(!parse::integers<4>("0 2 1 2 9").has_value(), "integers 拒绝多余整数");
    expect(!parse::integers<4>("0 2 1 x").has_value(), "integers 拒绝非整数");
    expect(!parse::integers<4>("0-0 1 0"), "整数之间缺少空白时不能把负号当作分隔符");
    expect(!parse::integers<4>("0 2 1 99999999999999999999"), "拒绝超出 int 范围的坐标");
    expect(!parse::integers<4>("").has_value(), "integers 拒绝空串");
}

void test_integers_6() {
    const auto valid = parse::integers<6>("1 2 3 4 5 6");
    expect(valid.has_value() && (*valid)[5] == 6, "integers 接受 6 个整数");
    expect(parse::integers<6>("1 1 2 3 4 5").has_value(),
           "integers 把重复编号留给 setup_custom 拒绝");

    expect(!parse::integers<6>("1 2 3 4 5").has_value(), "integers 拒绝 5 个整数");
    expect(!parse::integers<6>("1 2 3 4 5 6 7").has_value(), "integers 拒绝 7 个整数");
}

void test_separated_6() {
    const auto normal = parse::separated_integers<6>("1-2-3-4-5-6", '-');
    expect(normal.has_value() && (*normal)[0] == 1 && (*normal)[5] == 6,
           "separated_integers 接受用横线分隔的 6 个整数");
    expect(!parse::separated_integers<6>("1-2-3-4-5", '-').has_value(),
           "separated_integers 拒绝个数不足");
    expect(!parse::separated_integers<6>("1-2-3-4-5-6-7", '-').has_value(),
           "separated_integers 拒绝多余段");
    expect(!parse::separated_integers<6>("1--2-3-4-5-6", '-').has_value(),
           "separated_integers 拒绝空段");
    expect(!parse::separated_integers<6>("1-2-3-4-5-x", '-').has_value(),
           "separated_integers 拒绝非整数段");
    expect(!parse::separated_integers<6>(" 1-2-3-4-5-6", '-').has_value(),
           "separated_integers 拒绝前导空格");
    // 分隔符与负号同形，首段 "-1" 会被当成空段；这类语法只服务非负整数。
    expect(!parse::separated_integers<6>("-1-2-3-4-5-6", '-').has_value(),
           "separated_integers 不接受负号，因为分隔符与符号同形");
}

}  // namespace

int main() {
    test_uint32();
    test_integers_4();
    test_integers_6();
    test_separated_6();
    return test_support::finish();
}
