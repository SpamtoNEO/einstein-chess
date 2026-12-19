/// @file benchmarks/match_options.h
/// @brief 配对赛命令行选项与开局配置。

#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "match_runner.h"

namespace benchmark {

/// 单次调用的规模上限，读入报告与开赛前使用相同的检查。
inline constexpr int kMaxGames = 1'000'000;
inline constexpr int kMaxPlies = 10'000;

/// 每方六枚棋子的全排列数。
inline constexpr std::size_t kAllLayouts = 720;

/// @brief 解析并校验布阵文件或 CSV 中的排列。
[[nodiscard]] bool parse_layout_text(std::string_view text, core::Board::Layout& layout);

/// @brief 布阵集合的来源。
enum class LayoutKind {
    Builtin,  ///< 内置 8 个典型排列
    All,      ///< 全部 720 个排列，顺序固定，下标即 layout id
    Random,   ///< 用与对局相同的种子抽样，可复现
    File,     ///< 从文件读取，每行一个布阵
};

/// @brief 一个布阵来源的声明；由命令行解析得到，使用时才展开成具体布阵。
struct LayoutSource {
    LayoutKind kind = LayoutKind::Builtin;                            ///< 来源类型
    int count = static_cast<int>(benchmark::kDefaultLayouts.size());  ///< Builtin/Random 的数量
    std::string path;                                                 ///< File 的文件路径
};

/// @brief 校验命令行或 CSV 中的布阵来源声明，不打开外部文件。
/// @return 失败时返回 false 并写入 error，此时不要使用 source。
[[nodiscard]] bool parse_layout_source(std::string_view text, LayoutSource& source,
                                       std::string& error);

/// @brief 命令行选项；默认值在这里唯一登记。
struct Options {
    ai::PlayerConfig a = ai::level_preset();       ///< A 方组合
    ai::PlayerConfig b = ai::level_preset();       ///< B 方组合
    std::string weights_a;                         ///< A 方 n-tuple 权重路径
    std::string weights_b;                         ///< B 方 n-tuple 权重路径
    std::vector<std::string> params_a;             ///< A 方参数覆盖项
    std::vector<std::string> params_b;             ///< B 方参数覆盖项
    int games = benchmark::kDefaultGames;          ///< 总对局数
    std::uint32_t seed = benchmark::kDefaultSeed;  ///< 基准种子
    LayoutSource layouts_a;                        ///< A 方布阵来源
    LayoutSource layouts_b;                        ///< B 方布阵来源
    std::string start_from;                        ///< 起始局面文件，留空时按双方布阵来源开局
    int max_plies = benchmark::kDefaultMaxPlies;   ///< 单局手数上限
    std::string csv_path;                          ///< 逐局 CSV 输出路径
    std::vector<std::string> report_paths;         ///< 报告模式读入的 CSV
    bool help = false;                             ///< 显示帮助
};

/// @brief 打印命令行说明；默认值取自 Options，避免与执行器配置分叉。
void print_usage(std::ostream& out);

/// @brief 解析命令行；失败时把原因写入 error 并返回空。
/// @note 切分与"缺少值/未知参数"的判定交给 `parse::Args`，取值是否合法仍由本工具决定。
[[nodiscard]] std::optional<Options> parse_options(int argc, char** argv, std::string& error);

/// @brief 检查输出路径，展开布阵或指定起点，并复制双方的权重路径。
/// @return 成功时整体替换 config，失败时保留原配置并把原因写入 error。
[[nodiscard]] bool configure_match(const Options& options, MatchConfig& config, std::string& error);

/// @brief 一方组合的可读描述，包含实际生效的搜索参数。
[[nodiscard]] std::string describe_player(const ai::PlayerConfig& config);

/// @brief 把来源声明格式化成 spec 行里的短标记。
[[nodiscard]] std::string describe_layout_source(const LayoutSource& source);

}  // namespace benchmark
