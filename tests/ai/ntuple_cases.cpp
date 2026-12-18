/// @file tests/ai/ntuple_cases.cpp
/// @brief 检查单样本训练、权重读写、非法文件和使用权重的选步。

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "ai/ai.h"
#include "ai/fnv1a.h"
#include "ai/ntuple.h"
#include "core/rules.h"
#include "game_fixture.h"
#include "ntuple_training.h"
#include "search_cases.h"
#include "test_directory.h"
#include "test_support.h"

using search_cases::without_table;
using test_support::expect;
using test_support::make_thinking_state;
using test_support::put_piece;

namespace {

/// @brief n-tuple 测试权重。
constexpr const char* kNtuplePath = "test_ai_search_ntuple.bin";
constexpr const char* kMissingNtuplePath = "test_ai_search_missing.bin";

std::vector<std::uint8_t> read_bytes(const char* path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write_bytes(const char* path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
}

// 改动测试数据后重算校验和，确保加载器确实检查了目标字段。
void update_checksum(std::vector<std::uint8_t>& bytes) {
    const std::size_t payload_size = bytes.size() - sizeof(std::uint64_t);
    const std::uint64_t checksum = ai::detail::fnv1a64(bytes.data(), payload_size);
    for (std::size_t i = 0; i < sizeof(checksum); ++i) {
        bytes[payload_size + i] = static_cast<std::uint8_t>(checksum >> (8 * i));
    }
}

bool load_throws(const char* path) {
    try {
        [[maybe_unused]] const ai::detail::NtupleWeights& ignored =
            ai::detail::NtupleWeights::load(path);
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

void check_shared_update() {
    auto state = make_thinking_state(core::Side::Red, 2);
    put_piece(state, {2, 2}, core::Side::Red, 2);
    put_piece(state, {3, 3}, core::Side::Blue, 4);
    ai::detail::NtupleWeights model;
    ntuple_training::train_sample(model, {state, 1.0}, 0.25, 0.0);

    // 初值为零，预测 0.5，胜局只更新一次应得到 0.25 × (1 - 0.5)。
    // 不同的表分别看到两枚、一枚或零枚棋子，反转后可能重复命中同一项。
    bool shared_once = true;
    for (int red : {2, 5}) {
        for (int blue : {4, 3}) {
            state.current_dice = red;
            state.board.at({2, 2}).id = red;
            state.board.at({3, 3}).id = blue;
            const auto indices = model.active_indices(state);
            for (std::size_t i = 0; i < indices.size(); ++i) {
                const auto index = i * ai::detail::kNtupleTableSize + indices[i];
                shared_once = shared_once && model.weights()[index] == 0.125F;
            }
        }
    }
    expect(shared_once, "每组等价编号共享一次梯度更新");
}

void check_weight_values(const core::GameState& state,
                         const std::vector<std::uint8_t>& valid_bytes) {
    const ai::detail::NtupleWeights loaded = ai::detail::NtupleWeights::load(kNtuplePath);
    expect(loaded.tuples().size() == ai::detail::kNtupleTupleCount, "n-tuple 布局数量往返一致");
    expect(loaded.weights().size() == ai::detail::kNtupleWeightCount, "n-tuple 权重数量往返一致");
    expect(std::abs(loaded.value(state, core::Side::Red) - 0.5) < 1e-9,
           "零权重 n-tuple 的估值是 0.5");

    // 改一个确实命中当前局面的权重，估值必须偏离 0.5。
    ai::detail::NtupleWeights nonzero = loaded;
    const std::size_t active = loaded.active_indices(state).front();
    nonzero.weights()[active] = 1.0f;
    expect(std::abs(nonzero.value(state, core::Side::Red) - 0.5) > 1e-6,
           "非零权重会改变 n-tuple 估值");

    // 先用不同的权重尝试覆盖，检查原文件的每个字节都保持不变。
    bool overwrite_rejected = false;
    try {
        nonzero.save(kNtuplePath);
    } catch (const std::runtime_error&) {
        overwrite_rejected = true;
    }
    expect(overwrite_rejected && read_bytes(kNtuplePath) == valid_bytes, "已有权重不可被覆盖");
}

void check_nonfinite_weights(const std::vector<std::uint8_t>& valid_bytes) {
    ai::detail::NtupleWeights nonfinite;
    nonfinite.weights()[0] = std::nanf("");
    bool save_rejected = false;
    try {
        nonfinite.save(kMissingNtuplePath);
    } catch (const std::runtime_error&) {
        save_rejected = true;
    }
    expect(save_rejected, "n-tuple 保存拒绝非有限权重");

    // 再构造一个 checksum 正确、但权重含 NaN 的文件，确认加载端也会拒绝。
    auto nan_bytes = valid_bytes;
    const std::size_t payload_size = nan_bytes.size() - sizeof(std::uint64_t);
    const std::size_t weight_offset = payload_size - ai::detail::kNtupleWeightCount * sizeof(float);
    const float nan_weight = std::nanf("");
    std::memcpy(nan_bytes.data() + weight_offset, &nan_weight, sizeof(float));
    update_checksum(nan_bytes);
    write_bytes(kNtuplePath, nan_bytes);
    expect(load_throws(kNtuplePath), "n-tuple 加载拒绝校验和正确但含 NaN 的权重");
    write_bytes(kNtuplePath, valid_bytes);
}

void check_weight_cache(const std::vector<std::uint8_t>& valid_bytes) {
    using ai::detail::cached_ntuple_weights;
    const std::string other_path = "other.bin";
    ai::detail::NtupleWeights other;
    other.weights()[0] = 1.0F;
    other.save(other_path);
    const auto* first = &cached_ntuple_weights(kNtuplePath);
    const auto* second = &cached_ntuple_weights(other_path);
    expect(first != second && first == &cached_ntuple_weights(kNtuplePath),
           "双方交替走子时分别保留各自的权重");
    expect(cached_ntuple_weights(other_path).weights()[0] == 1.0F, "第二份权重独立计分");

    // 显式推进修改时间，不依赖文件系统的时间精度或测试执行速度。
    const auto time = std::filesystem::last_write_time(other_path);
    write_bytes(other_path.c_str(), valid_bytes);
    std::filesystem::last_write_time(other_path, time + std::chrono::seconds(10));
    expect(cached_ntuple_weights(other_path).weights()[0] == 0.0F, "同一文件更新后重新加载");
    write_bytes(other_path.c_str(), {0});
    std::filesystem::last_write_time(other_path, time + std::chrono::seconds(20));
    bool rejected = false;
    try {
        [[maybe_unused]] const auto& ignored = cached_ntuple_weights(other_path);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected, "文件损坏后不能用缓存里的旧权重继续走棋");
}

void check_move_replay(const core::GameState& state) {
    auto config = without_table(ai::Level::Mcts);
    config.eval = ai::EvalKind::Ntuple;
    config.weights_path = kNtuplePath;
    config.mcts.playouts = 200;
    config.mcts.leaf_search_depth = 1;
    ai::set_random_seed(2026);
    const core::Move first = ai::decide_move(state, config);
    ai::set_random_seed(2026);
    const core::Move second = ai::decide_move(state, config);
    expect(first == second, "n-tuple 档固定种子与配置复现同一着法");
    expect(core::rules::check_move(state.rules_view(), first.from, first.to).empty(),
           "n-tuple 档着法合法");

    auto search_ntuple = without_table(ai::Level::Search);
    search_ntuple.eval = ai::EvalKind::Ntuple;
    search_ntuple.weights_path = kNtuplePath;
    search_ntuple.expectiminimax.max_depth = 2;
    ai::set_random_seed(2026);
    const core::Move search_first = ai::decide_move(state, search_ntuple);
    ai::set_random_seed(2026);
    const core::Move search_second = ai::decide_move(state, search_ntuple);
    expect(search_first == search_second, "期望搜索 + n-tuple 固定种子复现同一着法");
    expect(core::rules::check_move(state.rules_view(), search_first.from, search_first.to).empty(),
           "期望搜索 + n-tuple 着法合法");
}

void check_weight_header(const std::vector<std::uint8_t>& valid_bytes) {
    constexpr std::size_t kMagicSize = 8;
    expect(std::memcmp(valid_bytes.data(), "EINTUPLE", kMagicSize) == 0,
           "新权重使用无版本号的标识");

    auto legacy = valid_bytes;
    std::memcpy(legacy.data(), "ENTUPLE2", kMagicSize);
    update_checksum(legacy);
    write_bytes(kNtuplePath, legacy);
    expect(!load_throws(kNtuplePath), "旧标识下的同版权重仍可加载");

    legacy[kMagicSize] ^= 1U;
    update_checksum(legacy);
    write_bytes(kNtuplePath, legacy);
    expect(load_throws(kNtuplePath), "旧标识不能绕过格式版本检查");
    write_bytes(kNtuplePath, valid_bytes);
}

void check_corrupt_files(const std::vector<std::uint8_t>& valid_bytes) {
    std::vector<std::uint8_t> corrupt = valid_bytes;
    corrupt.back() ^= 0xFFU;
    write_bytes(kNtuplePath, corrupt);
    expect(load_throws(kNtuplePath), "n-tuple checksum 损坏被拒绝");

    corrupt = valid_bytes;
    corrupt.front() ^= 0xFFU;
    update_checksum(corrupt);
    write_bytes(kNtuplePath, corrupt);
    expect(load_throws(kNtuplePath), "n-tuple magic 损坏被拒绝");

    corrupt = valid_bytes;
    corrupt.pop_back();
    write_bytes(kNtuplePath, corrupt);
    expect(load_throws(kNtuplePath), "n-tuple 文件截断被拒绝");

    expect(load_throws(kMissingNtuplePath), "n-tuple 权重缺失被拒绝");
}

}  // namespace

void search_cases::check_ntuple_weights() {
    check_shared_update();
    const test_support::TestDirectory sandbox;
    ai::detail::NtupleWeights weights;
    weights.save(kNtuplePath);
    const auto valid_bytes = read_bytes(kNtuplePath);
    // 后面要按偏移改写权重和校验和。文件太短时先报错，避免用无效的下标构造坏样本。
    constexpr auto minimum_size =
        ai::detail::kNtupleWeightCount * sizeof(float) + sizeof(std::uint64_t);
    expect(valid_bytes.size() >= minimum_size, "n-tuple 权重文件可读");
    if (valid_bytes.size() < minimum_size) {
        return;
    }

    core::GameState state = make_thinking_state(core::Side::Red, 1);
    put_piece(state, {0, 0}, core::Side::Red, 1);
    put_piece(state, {2, 2}, core::Side::Red, 2);
    put_piece(state, {4, 4}, core::Side::Blue, 1);

    check_weight_values(state, valid_bytes);
    check_weight_header(valid_bytes);
    check_nonfinite_weights(valid_bytes);
    check_weight_cache(valid_bytes);
    check_move_replay(state);
    check_corrupt_files(valid_bytes);
}
