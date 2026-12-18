/// @file tests/core/fnv1a_test.cpp
/// @brief 标准 FNV-1a 64 位的已知向量与流式调用测试。
///
/// 这里只验证哈希算法本身；AI 播种、图去重与权重校验的集成由各自用例覆盖。

#include "ai/fnv1a.h"

#include <cstdint>
#include <string_view>

#include "test_support.h"

using test_support::expect;

namespace {

void test_known_vectors() {
    const auto hash = [](std::string_view text) {
        return ai::detail::fnv1a64(text.data(), text.size());
    };

    expect(hash("") == 0xcbf29ce484222325ULL, "空串等于 FNV-1a 64 偏移基");
    expect(hash("a") == 0xaf63dc4c8601ec8cULL, "单字节 a 的 FNV-1a 64");
    expect(hash("foobar") == 0x85944171f73967e8ULL, "foobar 的 FNV-1a 64");
}

void test_streaming_matches_one_shot() {
    constexpr std::string_view kText = "einstein";
    ai::detail::Fnv1a64 streamed;
    for (const char ch : kText) {
        streamed.update(static_cast<std::uint8_t>(ch));
    }

    expect(streamed.value() == ai::detail::fnv1a64(kText.data(), kText.size()),
           "逐字节更新与一次计算一致");
}

}  // namespace

int main() {
    test_known_vectors();
    test_streaming_matches_one_shot();
    return test_support::finish();
}
