/// @file benchmarks/match_report.h
/// @brief 配对赛的现场汇总与 CSV 重算。

#pragma once

#include <string>
#include <vector>

#include "match_options.h"

namespace benchmark {

/// @brief 打印比赛结果，按需新建逐局 CSV，拒绝覆盖已有文件。
/// @pre result 来自同一份 config，布阵下标与配置对应。
/// @throws std::runtime_error 无法写出 CSV。
void report_match(const Options& options, const MatchConfig& config, const MatchResult& result);

/// @brief 合并配对赛的逐局 CSV 并打印汇总。
/// @return 文件有效但含异常中断的对局时返回 false，否则返回 true。
/// @throws std::runtime_error 缺少输入、读取失败、记录无效或分片不兼容。
[[nodiscard]] bool report_csv(const std::vector<std::string>& paths);

}  // namespace benchmark
