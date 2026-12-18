/// @file tests/support/test_support.h
/// @brief 测试断言与结果汇总。同一测试进程的各编译单元共用失败计数。

#pragma once

#include <iostream>
#include <string_view>

namespace test_support {

/// @brief 当前测试进程累计的失败断言数。
inline int failures = 0;

/// @brief 逐条输出断言结果。失败时记录调用位置并累加计数，后续断言继续执行。
/// @note file 和 line 由编译器在调用处填入。
inline void expect(bool condition, std::string_view what, const char* file = __builtin_FILE(),
                   int line = __builtin_LINE()) {
    if (condition) {
        std::cout << "通过 " << what << '\n';
        return;
    }
    std::cout << "失败 " << file << ':' << line << ": " << what << '\n';
    ++failures;
}

/// @brief 打印汇总。全部通过返回 0，有失败返回 1。
[[nodiscard]] inline int finish() {
    if (failures == 0) {
        std::cout << "全部通过\n";
        return 0;
    }
    std::cout << failures << " 处断言失败\n";
    return 1;
}

}  // namespace test_support
