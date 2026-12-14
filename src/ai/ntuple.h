/// @file src/ai/ntuple.h
/// @brief n-tuple 价值网络的权重格式、局面编码与推理接口。
///
/// 权重是一组固定布局的小查找表：每个 tuple 取棋盘上 4 个格子，把 4 个格子的
/// 13 态编码拼成一个下标，8 个 tuple 的权重求和后过 sigmoid，得到当前行棋方的胜率。
/// 训练在离线工具 `einstein_train_ntuple` 中完成，运行时只读权重文件。

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/game_state.h"
#include "core/types.h"

namespace ai::detail {

/// @brief 每个 tuple 覆盖的格子数。
inline constexpr int kNtupleTupleSize = 4;

/// @brief tuple 数量。
inline constexpr int kNtupleTupleCount = 8;

/// @brief 单格状态数：0 空，己方 1..kPiecesPerSide，对方 1..kPiecesPerSide 加偏移。
inline constexpr int kNtupleStateCount = 1 + 2 * core::Board::kPiecesPerSide;

/// @brief 单个 tuple 的查找表大小（kNtupleStateCount ^ kNtupleTupleSize）。
inline constexpr int kNtupleTableSize = [] {
    int size = 1;
    for (int i = 0; i < kNtupleTupleSize; ++i) {
        size *= kNtupleStateCount;
    }
    return size;
}();

/// @brief 8 个 tuple 的权重总数。
inline constexpr std::size_t kNtupleWeightCount =
    static_cast<std::size_t>(kNtupleTupleCount) * static_cast<std::size_t>(kNtupleTableSize);

/// @brief 一个 tuple 的格子布局，按取值顺序排列。
struct NtupleTuple {
    std::array<std::uint8_t, kNtupleTupleSize> cells{};
};

/// @brief n-tuple 权重与推理。
///
/// 权重文件使用小端二进制格式，加载时校验 magic、版本、布局与 checksum；
/// 推理只读，不修改对象，可在多个决策线程间共享。
class NtupleWeights {
public:
    /// @brief 构造全零权重；主要用于训练器初始化与测试。
    NtupleWeights();

    /// @brief 从文件加载权重。
    /// @param path 权重文件路径
    /// @return 加载后的权重
    /// @throws std::runtime_error 文件不存在、格式不符、校验失败或权重数量不对
    [[nodiscard]] static NtupleWeights load(const std::string& path);

    /// @brief 把权重写入新文件；目标已存在时拒绝，不覆盖。
    /// @param path 输出路径；父目录必须已存在，目标文件本身不得存在
    /// @throws std::runtime_error 目标或 `<path>.tmp` 已存在、父目录缺失或无法写入
    void save(const std::string& path) const;

    /// @brief 8 个 tuple 的布局。
    [[nodiscard]] const std::array<NtupleTuple, kNtupleTupleCount>& tuples() const noexcept;

    /// @brief 只读权重，按 tuple 顺序连续存放。
    [[nodiscard]] const std::vector<float>& weights() const noexcept;

    /// @brief 可写权重，供离线训练器更新。
    [[nodiscard]] std::vector<float>& weights() noexcept;

    /// @brief 计算当前行棋方视角的胜率。
    /// @param state 当前对局状态
    /// @param perspective 评估视角的一方；与行棋方不同则返回 1 - v
    /// @return [0, 1] 的胜率；无行棋方时返回 0.5，终局返回 0/1
    [[nodiscard]] double value(const core::GameState& state, core::Side perspective) const;

    /// @brief 当前行棋方视角下，8 个 tuple 的查找表下标。
    /// @param state 当前对局状态
    /// @return 8 个下标；无行棋方时全部为 0
    [[nodiscard]] std::array<std::size_t, kNtupleTupleCount> active_indices(
        const core::GameState& state) const;

private:
    std::array<NtupleTuple, kNtupleTupleCount> tuples_{};
    std::vector<float> weights_;
};

/// @brief 默认权重文件路径：优先环境变量，其次从当前目录向上找 `data/`。
/// @return 找到的路径；都不存在时返回首个候选路径，交给加载器报错
[[nodiscard]] std::string default_ntuple_weights_path();

/// @brief 按路径缓存权重：跨决策复用同一份已加载的权重。
/// @param path 权重文件路径
/// @return 缓存对象的引用，生命周期到进程结束
/// @throws std::runtime_error 文件不存在、读取失败或格式不符
/// @note 只在单线程内使用（界面与命令行各自只有一条决策线程）。文件被替换时
///       以修改时间判定并重新加载，因此训练完新权重不必重启进程。
[[nodiscard]] const NtupleWeights& cached_ntuple_weights(const std::string& path);

}  // namespace ai::detail
