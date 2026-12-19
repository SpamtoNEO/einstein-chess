/// @file src/ui/cli/cli_options.cpp
/// @brief CLI 启动参数与控制台设置。

#include "cli_options.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "parse/args.h"
#include "parse/integer.h"
#include "storage/save_manager.h"

namespace cli {

void setup_console() {
#ifdef _WIN32
    // 直接调用 Win32 API，避免子进程读走重定向输入的第一行。
    const bool output_ok = SetConsoleOutputCP(CP_UTF8) != 0;
    const bool input_ok = SetConsoleCP(CP_UTF8) != 0;
    if (!output_ok || !input_ok) {
        std::cerr << "警告：无法将 Windows 控制台切换到 UTF-8，中文可能显示异常。\n";
    }
#endif
}

std::optional<Options> parse_options(int argc, char* argv[]) {
    Options options{std::string(storage::kDefaultDbPath), std::nullopt};
    constexpr std::array<parse::OptionSpec, 3> kOptionSpecs{{
        {"--help", false, ""},
        {"--seed", true, "<n>"},
        {"--db", true, "<路径>"},
    }};
    parse::Args args(argc, argv, kOptionSpecs);
    parse::Args::Option option;
    while (true) {
        const auto status = args.next(option);
        if (status == parse::Args::Status::Done) {
            break;
        }
        const std::string_view name = option.name;
        if (status == parse::Args::Status::Positional) {
            std::cerr << "多余的参数: " << option.value << "\n";
            return std::nullopt;
        }
        if (status == parse::Args::Status::Unknown) {
            std::cerr << "未知参数: " << name << "（可用: " << args.usage() << "）\n";
            return std::nullopt;
        }
        if (status == parse::Args::Status::UnexpectedValue) {
            std::cerr << name << " 不接受参数值\n";
            return std::nullopt;
        }
        if (name == "--help") {
            options.help = true;
            return options;
        }
        if (status == parse::Args::Status::MissingValue && name == "--seed") {
            std::cerr << "--seed 需要一个 0.." << std::numeric_limits<std::uint32_t>::max()
                      << " 的整数\n";
            return std::nullopt;
        }
        if (status == parse::Args::Status::MissingValue) {
            std::cerr << "--db 需要一个存档文件路径\n";
            return std::nullopt;
        }
        if (name == "--seed") {
            const auto seed = parse::uint32(option.value);
            if (!seed) {
                std::cerr << "--seed 需要一个 0.." << std::numeric_limits<std::uint32_t>::max()
                          << " 的整数，收到: " << std::string(option.value) << "\n";
                return std::nullopt;
            }
            options.seed = *seed;
            continue;
        }
        // 走到这里只剩 --db。
        options.db_path = option.value;
        if (options.db_path.empty()) {
            std::cerr << "--db 的路径不能为空\n";
            return std::nullopt;
        }
        if (options.db_path == ":memory:") {
            std::cerr << "--db 需要一个存档文件路径，:memory: 中的对局会在退出后丢失\n";
            return std::nullopt;
        }
    }
    return options;
}

std::string absolute_db_path(std::string_view path) {
    return std::filesystem::absolute(std::filesystem::u8path(path)).u8string();
}

}  // namespace cli
