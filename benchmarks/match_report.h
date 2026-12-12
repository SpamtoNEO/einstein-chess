/// @file benchmarks/match_report.h
/// @brief 配对赛的现场汇总与 CSV 重算。

#pragma once

#include "match_options.h"

namespace benchmark {

/// @brief 打印比赛结果，按需写入逐局 CSV。
void report_match(const Options& options, const MatchConfig& config, const MatchResult& result);

/// @brief 合并逐局 CSV 并打印汇总；有异常对局时返回 false。
[[nodiscard]] bool report_csv(const std::vector<std::string>& paths);

}  // namespace benchmark
