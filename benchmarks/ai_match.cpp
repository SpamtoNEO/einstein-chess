/// @file benchmarks/ai_match.cpp
/// @brief 运行 AI 配对赛，或从已有的 CSV 重算报告。

#include <exception>
#include <iostream>
#include <string>

#include "ai/endgame.h"
#include "match_options.h"
#include "match_report.h"
#include "match_runner.h"

int main(int argc, char** argv) {
    std::string error;
    const auto parsed = benchmark::parse_options(argc, argv, error);
    if (!parsed.has_value()) {
        std::cerr << "参数错误: " << error << "\n";
        benchmark::print_usage(std::cerr);
        return 2;
    }
    if (parsed->help) {
        benchmark::print_usage(std::cout);
        return 0;
    }

    try {
        if (!parsed->report_paths.empty()) {
            return benchmark::report_csv(parsed->report_paths) ? 0 : 1;
        }
        benchmark::MatchConfig config;
        if (!benchmark::configure_match(*parsed, config, error)) {
            std::cerr << "参数错误: " << error << "\n";
            return 2;
        }

        // 在赛前校验并加载，避免把一次性的读表开销计到先手的第一步。
        if (config.a.endgame_enabled() || config.b.endgame_enabled()) {
            (void)ai::detail::endgame::table();
        }
        const benchmark::MatchResult result = benchmark::run_match(config);
        benchmark::report_match(*parsed, config, result);
        return result.errors == 0 ? 0 : 1;
    } catch (const std::exception& exception) {
        std::cerr << "匹配失败: " << exception.what() << "\n";
        return 1;
    }
}
