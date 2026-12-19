/// @file tests/cli/parse_args_test.cpp
/// @brief 验证命令行选项和值的切分及错误处理。

#include <array>
#include <string>
#include <type_traits>
#include <vector>

#include "parse/args.h"
#include "test_support.h"

using test_support::expect;

namespace {

constexpr std::array<parse::OptionSpec, 3> kSpecs{{
    {"--seed", true, "<n>"},
    {"--db", true, "<路径>"},
    {"--no-augment", false, ""},
}};

using Specs = std::remove_const_t<decltype(kSpecs)>;
static_assert(std::is_constructible_v<parse::Args, int, char**, const Specs&>);
static_assert(std::is_constructible_v<parse::Args, int, char**, Specs&>);
static_assert(!std::is_constructible_v<parse::Args, int, char**, Specs&&>);
static_assert(!std::is_constructible_v<parse::Args, int, char**, const Specs&&>);

// argv[0] 留给程序名。返回的指针借用 storage 中各字符串的缓冲区。
std::vector<char*> make_argv(std::vector<std::string>& storage) {
    storage.insert(storage.begin(), "einstein_test");
    std::vector<char*> argv;
    argv.reserve(storage.size());
    for (auto& item : storage) {
        argv.push_back(item.data());
    }
    return argv;
}

void test_scan() {
    std::vector<std::string> storage{"--seed", "42", "--db", "save.db"};
    std::vector<char*> argv = make_argv(storage);
    parse::Args args(static_cast<int>(argv.size()), argv.data(), kSpecs);

    parse::Args::Option option;
    expect(args.next(option) == parse::Args::Status::Option, "读出 --seed");
    expect(option.name == "--seed" && option.value == "42", "--seed 带上了值");

    expect(args.next(option) == parse::Args::Status::Option, "读出 --db");
    expect(option.name == "--db" && option.value == "save.db", "--db 带上了值");

    expect(args.next(option) == parse::Args::Status::Done, "参数读完返回 Done");
}

void test_inline_value() {
    std::vector<std::string> storage{"--seed=7", "--db=a b"};
    std::vector<char*> argv = make_argv(storage);
    parse::Args args(static_cast<int>(argv.size()), argv.data(), kSpecs);

    parse::Args::Option option;
    expect(args.next(option) == parse::Args::Status::Option, "接受 --seed=7");
    expect(option.name == "--seed" && option.value == "7", "--seed=7 的值是 7");

    expect(args.next(option) == parse::Args::Status::Option, "接受 --db= 带空格的值");
    expect(option.name == "--db" && option.value == "a b", "--db= 保住空格");
}

void test_flag_and_positional() {
    std::vector<std::string> storage{"--no-augment", "extra"};
    std::vector<char*> argv = make_argv(storage);
    parse::Args args(static_cast<int>(argv.size()), argv.data(), kSpecs);

    parse::Args::Option option;
    expect(args.next(option) == parse::Args::Status::Option, "读出无值选项");
    expect(!option.has_value, "无值选项 has_value 为 false");

    expect(args.next(option) == parse::Args::Status::Positional, "识别位置参数");
    expect(option.value == "extra", "位置参数的值正确");

    std::string_view value;
    std::vector<std::string> more{"first", "second"};
    std::vector<char*> more_argv = make_argv(more);
    parse::Args pos(static_cast<int>(more_argv.size()), more_argv.data(), kSpecs);
    expect(pos.take_positional(value) && value == "first", "take_positional 取第一个");
    expect(pos.take_positional(value) && value == "second", "take_positional 取第二个");
    expect(!pos.take_positional(value), "位置参数耗尽后返回 false");
}

void test_errors() {
    std::vector<std::string> unknown_storage{"--bogus"};
    std::vector<char*> unknown_argv = make_argv(unknown_storage);
    parse::Args unknown(static_cast<int>(unknown_argv.size()), unknown_argv.data(), kSpecs);
    parse::Args::Option option;
    expect(unknown.next(option) == parse::Args::Status::Unknown, "未知选项返回 Unknown");
    expect(option.name == "--bogus", "Unknown 时仍报告名字");

    std::vector<std::string> missing_storage{"--db"};
    std::vector<char*> missing_argv = make_argv(missing_storage);
    parse::Args missing(static_cast<int>(missing_argv.size()), missing_argv.data(), kSpecs);
    expect(missing.next(option) == parse::Args::Status::MissingValue, "末位缺值返回 MissingValue");
    expect(option.name == "--db", "MissingValue 时仍报告名字");

    std::vector<std::string> next_option_storage{"--db", "--seed", "1"};
    std::vector<char*> next_option_argv = make_argv(next_option_storage);
    parse::Args next_option(static_cast<int>(next_option_argv.size()), next_option_argv.data(),
                            kSpecs);
    expect(next_option.next(option) == parse::Args::Status::MissingValue,
           "下一个参数是选项时也算缺值");

    std::vector<std::string> flag_value_storage{"--no-augment=1"};
    std::vector<char*> flag_value_argv = make_argv(flag_value_storage);
    parse::Args flag_value(static_cast<int>(flag_value_argv.size()), flag_value_argv.data(),
                           kSpecs);
    expect(flag_value.next(option) == parse::Args::Status::UnexpectedValue,
           "无值选项写了 =值 返回 UnexpectedValue");
}

void test_help_alias_and_terminator() {
    const std::array<parse::OptionSpec, 2> specs{{{"--help", false, ""}, {"--db", true, "<路径>"}}};

    std::vector<std::string> help_storage{"-h"};
    std::vector<char*> help_argv = make_argv(help_storage);
    parse::Args help(static_cast<int>(help_argv.size()), help_argv.data(), specs);
    parse::Args::Option option;
    expect(help.next(option) == parse::Args::Status::Option, "-h 被识别为选项");
    expect(option.name == "--help", "-h 等价于 --help");

    std::vector<std::string> terminator_storage{"--", "--db", "x.db", "-h"};
    std::vector<char*> terminator_argv = make_argv(terminator_storage);
    parse::Args terminator(static_cast<int>(terminator_argv.size()), terminator_argv.data(), specs);
    std::string_view value;
    expect(terminator.next(option) == parse::Args::Status::Positional, "-- 之后一律按位置参数");
    expect(option.value == "--db", "-- 之后的 --db 原样成为位置参数");
    expect(terminator.take_positional(value) && value == "x.db", "位置参数继续按顺序读出");
    expect(terminator.take_positional(value) && value == "-h", "-- 之后的 -h 也是位置参数");

    std::vector<std::string> files{"first", "-h", "--", "--file", "-h", "--"};
    const auto paths = make_argv(files);
    parse::Args reader(static_cast<int>(paths.size()), paths.data(), specs);
    expect(reader.take_positional(value) && value == "first", "接受第一个文件名");
    expect(!reader.take_positional(value) && reader.next(option) == parse::Args::Status::Option &&
               option.name == "--help",
           "读取多个文件时把 -h 留给选项解析");
    expect(reader.take_positional(value) && value == "--file", "读取文件名时跳过终止符");
    expect(reader.next(option) == parse::Args::Status::Positional && option.value == "-h",
           "两种读取方式共用终止符状态");
    expect(reader.take_positional(value) && value == "--", "只有第一个 -- 结束选项扫描");

    std::vector<std::string> literals{"--db=-h", "--db=--", "--"};
    const auto literal_args = make_argv(literals);
    parse::Args inline_paths(static_cast<int>(literal_args.size()), literal_args.data(), specs);
    expect(inline_paths.next(option) == parse::Args::Status::Option && option.value == "-h" &&
               inline_paths.next(option) == parse::Args::Status::Option && option.value == "--",
           "等号后的 -h 和 -- 按字面值读取");
    expect(!inline_paths.take_positional(value) &&
               inline_paths.next(option) == parse::Args::Status::Done,
           "末尾的终止符不占一个文件名");
}

void test_usage() {
    std::vector<std::string> storage{};
    std::vector<char*> argv = make_argv(storage);
    parse::Args args(0, argv.data(), kSpecs);
    expect(args.usage() == "--seed <n>, --db <路径>, --no-augment", "用法提示按清单拼接");
}

}  // namespace

int main() {
    test_scan();
    test_inline_value();
    test_flag_and_positional();
    test_errors();
    test_help_alias_and_terminator();
    test_usage();
    return test_support::finish();
}
