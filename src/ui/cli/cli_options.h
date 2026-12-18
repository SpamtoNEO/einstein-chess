/// @file src/ui/cli/cli_options.h
/// @brief 命令行启动参数与控制台设置。

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cli {

struct Options {
    std::string db_path;
    std::optional<std::uint32_t> seed;
    bool help = false;
};

/// Windows 下切换控制台输入输出编码，其他平台保持原样。
void setup_console();

/// 参数错误时向标准错误输出原因并返回空值。
[[nodiscard]] std::optional<Options> parse_options(int argc, char* argv[]);

/// @brief 返回用于展示的 UTF-8 绝对路径。
/// @throws std::filesystem::filesystem_error 无法取得绝对路径。
[[nodiscard]] std::string absolute_db_path(std::string_view path);

}  // namespace cli
