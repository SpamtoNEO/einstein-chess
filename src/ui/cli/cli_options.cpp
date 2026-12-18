/// @file src/ui/cli/cli_options.cpp
/// @brief CLI 启动设置。Windows 的控制台、启动参数和 SQLite 使用的编码可能不同。

#include "cli_options.h"

#include <array>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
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

namespace {

#ifdef _WIN32
std::wstring multi_byte_to_wide(UINT code_page, std::string_view text) {
    if (text.empty()) {
        return {};
    }
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::runtime_error("路径过长，无法转换");
    }
    const int width =
        MultiByteToWideChar(code_page, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (width <= 0) {
        throw std::runtime_error("无法把路径从当前代码页转换为宽字符");
    }
    std::wstring wide(static_cast<std::size_t>(width), L'\0');
    if (MultiByteToWideChar(code_page, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                            width) != width) {
        throw std::runtime_error("无法把路径从当前代码页转换为宽字符");
    }
    return wide;
}

std::string wide_to_utf8(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::runtime_error("路径过长，无法转换为 UTF-8");
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                          nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) {
        throw std::runtime_error("无法把路径转换为 UTF-8");
    }
    std::string result(static_cast<std::size_t>(bytes), '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                            bytes, nullptr, nullptr) != bytes) {
        throw std::runtime_error("无法把路径转换为 UTF-8");
    }
    return result;
}

// main 的参数按系统代码页解释，SQLite 的文件名按 UTF-8 解释。
std::string argv_to_utf8(std::string_view text) {
    return wide_to_utf8(multi_byte_to_wide(CP_ACP, text));
}

std::filesystem::path path_from_utf8(std::string_view text) {
    return std::filesystem::path(multi_byte_to_wide(CP_UTF8, text));
}

std::string path_to_utf8(const std::filesystem::path& path) {
    return wide_to_utf8(path.wstring());
}
#else
std::string argv_to_utf8(std::string_view text) {
    return std::string(text);
}

std::filesystem::path path_from_utf8(std::string_view text) {
    return std::filesystem::path(text);
}

std::string path_to_utf8(const std::filesystem::path& path) {
    return path.string();
}
#endif

}  // namespace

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
        const parse::Args::Status status = args.next(option);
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
            std::cerr << "--seed 需要一个 0.." << std::numeric_limits<unsigned int>::max()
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
                std::cerr << "--seed 需要一个 0.." << std::numeric_limits<unsigned int>::max()
                          << " 的整数，收到: " << std::string(option.value) << "\n";
                return std::nullopt;
            }
            options.seed = *seed;
            continue;
        }
        // 走到这里只剩 --db。
        try {
            options.db_path = argv_to_utf8(option.value);
        } catch (const std::exception& exception) {
            std::cerr << "--db 的路径无法转换为 UTF-8: " << exception.what() << "\n";
            return std::nullopt;
        }
        if (options.db_path.empty()) {
            std::cerr << "--db 的路径不能为空\n";
            return std::nullopt;
        }
    }
    return options;
}

std::string absolute_db_path(std::string_view path) {
    return path_to_utf8(std::filesystem::absolute(path_from_utf8(path)));
}

}  // namespace cli
