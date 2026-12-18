/// @file src/ai/ntuple.cpp
/// @brief n-tuple 权重文件的读写、局面编码与价值推理。

#include "ntuple.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "core/board.h"
#include "core/game_state.h"
#include "core/types.h"
#include "fnv1a.h"

namespace ai::detail {

namespace {

constexpr std::string_view kMagic = "EINTUPLE";
constexpr std::uint32_t kVersion = 3;
constexpr char kDefaultWeightsPath[] = "data/ntuple_einstein.bin";

// 把二维坐标转成棋盘线性下标；布局只依赖 Board::kSize。
constexpr std::uint8_t cell_index(int x, int y) {
    return static_cast<std::uint8_t>(static_cast<std::size_t>(x) * core::Board::kSize +
                                     static_cast<std::size_t>(y));
}

// 这些 tuple 覆盖整个棋盘。分组和组内顺序共同决定权重下标，必须与权重文件一致。
constexpr std::array<NtupleTuple, kNtupleTupleCount> kTuples{{
    NtupleTuple{{cell_index(4, 4), cell_index(4, 3), cell_index(3, 4), cell_index(3, 3)}},
    NtupleTuple{{cell_index(2, 2), cell_index(2, 3), cell_index(3, 2), cell_index(3, 3)}},
    NtupleTuple{{cell_index(0, 0), cell_index(0, 1), cell_index(1, 0), cell_index(1, 1)}},
    NtupleTuple{{cell_index(0, 4), cell_index(1, 3), cell_index(2, 2), cell_index(3, 1)}},
    NtupleTuple{{cell_index(0, 0), cell_index(1, 1), cell_index(2, 2), cell_index(3, 3)}},
    NtupleTuple{{cell_index(4, 0), cell_index(4, 2), cell_index(2, 4), cell_index(2, 2)}},
    NtupleTuple{{cell_index(0, 2), cell_index(1, 2), cell_index(2, 1), cell_index(2, 0)}},
    NtupleTuple{{cell_index(0, 3), cell_index(1, 4), cell_index(3, 0), cell_index(4, 1)}},
}};

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_u64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_float(std::vector<std::uint8_t>& bytes, float value) {
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "float 必须是 32 位");
    std::memcpy(&bits, &value, sizeof(bits));
    append_u32(bytes, bits);
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t& offset) {
    if (offset + 4U > bytes.size()) {
        throw std::runtime_error("n-tuple 权重文件不完整");
    }
    std::uint32_t value = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        value |= static_cast<std::uint32_t>(bytes[offset]) << shift;
        ++offset;
    }
    return value;
}

std::uint64_t read_u64(const std::vector<std::uint8_t>& bytes, std::size_t& offset) {
    if (offset + 8U > bytes.size()) {
        throw std::runtime_error("n-tuple 权重文件不完整");
    }
    std::uint64_t value = 0;
    for (int shift = 0; shift < 64; shift += 8) {
        value |= static_cast<std::uint64_t>(bytes[offset]) << shift;
        ++offset;
    }
    return value;
}

float read_float(const std::vector<std::uint8_t>& bytes, std::size_t& offset) {
    const std::uint32_t bits = read_u32(bytes, offset);
    float value = 0.0F;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// 权重文件的合法长度由格式常量唯一决定：头部 + tuple 表 + 权重 + 校验和。
// 读取时按这个长度精确分配，不信任文件自己报告的大小（伪造长度会触发巨额分配）。
constexpr std::size_t kWeightFileSize = kMagic.size() + 5U * sizeof(std::uint32_t) +
                                        kNtupleTupleCount * kNtupleTupleSize +
                                        kNtupleWeightCount * sizeof(float) + sizeof(std::uint64_t);

std::vector<std::uint8_t> read_file(const std::string& path) {
    // Qt 和存档传入 UTF-8，Windows 上按同一编码转成系统路径。
    const auto file = std::filesystem::u8path(path);
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) {
        throw std::runtime_error("无法打开 n-tuple 权重，请选择普通文件: " + path);
    }
    std::ifstream input{file, std::ios::binary};
    if (!input) {
        throw std::runtime_error("无法打开 n-tuple 权重文件: " + path);
    }
    std::vector<std::uint8_t> bytes(kWeightFileSize);
    if (!input.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(kWeightFileSize))) {
        throw std::runtime_error("n-tuple 权重文件过短: " + path);
    }
    // 多一个字节也算损坏：格式是定长的，尾部残留说明文件被拼接或写坏。
    char extra = '\0';
    if (input.read(&extra, 1)) {
        throw std::runtime_error("n-tuple 权重文件长度不符: " + path);
    }
    return bytes;
}

// 把局面转成“行棋方视角”的 kCellCount 格编码：行棋方为红、目标在右下角。
// 行棋方是蓝时旋转 180° 并交换红蓝，这样红蓝两个视角共享同一组权重。
std::array<int, core::Board::kCellCount> canonical_cells(const core::GameState& state) {
    std::array<int, core::Board::kCellCount> cells{};
    const core::Side mover = state.current_side;
    if (mover == core::Side::None) {
        return cells;
    }
    const bool rotate = (mover == core::Side::Blue);
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const std::size_t source_x = rotate ? core::Board::kSize - 1U - x : x;
            const std::size_t source_y = rotate ? core::Board::kSize - 1U - y : y;
            const core::Piece& piece = state.board.at({source_x, source_y});
            int code = 0;
            if (piece.side != core::Side::None) {
                // 行棋方自己的棋子是 1..kPiecesPerSide，对方加同一偏移；编号本身保持 1..kPiecesPerSide。
                code = piece.id + (piece.side == mover ? 0 : core::Board::kPiecesPerSide);
            }
            cells[x * core::Board::kSize + y] = code;
        }
    }
    return cells;
}

std::size_t tuple_index(const NtupleTuple& tuple,
                        const std::array<int, core::Board::kCellCount>& cells) {
    std::size_t index = 0;
    for (const std::uint8_t cell : tuple.cells) {
        index = index * static_cast<std::size_t>(kNtupleStateCount) +
                static_cast<std::size_t>(cells[cell]);
    }
    return index;
}

double sigmoid(double value) {
    const double clamped = std::clamp(value, -30.0, 30.0);
    return 1.0 / (1.0 + std::exp(-clamped));
}

}  // namespace

NtupleWeights::NtupleWeights() : tuples_(kTuples), weights_(kNtupleWeightCount, 0.0F) {
}

NtupleWeights NtupleWeights::load(const std::string& path) {
    const std::vector<std::uint8_t> bytes = read_file(path);

    // 旧权重也用独立的 version 字段，文件标识只用于辨认类型。
    const std::string_view magic(reinterpret_cast<const char*>(bytes.data()), kMagic.size());
    if (magic != kMagic && magic != "ENTUPLE2") {
        throw std::runtime_error("n-tuple 权重文件 magic 不符: " + path);
    }
    std::size_t offset = kMagic.size();
    const std::uint32_t version = read_u32(bytes, offset);
    const std::uint32_t tuple_count = read_u32(bytes, offset);
    const std::uint32_t tuple_size = read_u32(bytes, offset);
    const std::uint32_t state_count = read_u32(bytes, offset);
    const std::uint32_t board_size = read_u32(bytes, offset);
    if (version != kVersion || tuple_count != static_cast<std::uint32_t>(kNtupleTupleCount) ||
        tuple_size != static_cast<std::uint32_t>(kNtupleTupleSize) ||
        state_count != static_cast<std::uint32_t>(kNtupleStateCount) ||
        board_size != static_cast<std::uint32_t>(core::Board::kSize)) {
        throw std::runtime_error("n-tuple 权重文件版本或布局不匹配: " + path);
    }

    NtupleWeights result;
    for (NtupleTuple& tuple : result.tuples_) {
        for (std::uint8_t& cell : tuple.cells) {
            if (offset >= bytes.size()) {
                throw std::runtime_error("n-tuple 权重文件不完整: " + path);
            }
            cell = bytes[offset];
            ++offset;
            if (static_cast<std::size_t>(cell) >= core::Board::kSize * core::Board::kSize) {
                throw std::runtime_error("n-tuple 权重文件的 tuple 格子越界: " + path);
            }
        }
    }
    // 文件里的 tuple 布局必须与编译期常量一致：拿别的布局训练出来的权重算出的
    // 索引完全不同，静默加载会把棋力变成噪声。
    for (std::size_t i = 0; i < result.tuples_.size(); ++i) {
        if (result.tuples_[i].cells != kTuples[i].cells) {
            throw std::runtime_error("n-tuple 权重文件的 tuple 布局与本程序不符: " + path);
        }
    }

    const std::size_t weight_bytes = kNtupleWeightCount * sizeof(float);
    if (offset + weight_bytes + sizeof(std::uint64_t) != bytes.size()) {
        throw std::runtime_error("n-tuple 权重文件长度不符: " + path);
    }
    std::size_t checksum_offset = bytes.size() - sizeof(std::uint64_t);
    const std::uint64_t expected_checksum = read_u64(bytes, checksum_offset);
    const std::size_t payload_size = bytes.size() - sizeof(std::uint64_t);
    if (fnv1a64(bytes.data(), payload_size) != expected_checksum) {
        throw std::runtime_error("n-tuple 权重文件 checksum 不符: " + path);
    }

    for (float& weight : result.weights_) {
        weight = read_float(bytes, offset);
        if (!std::isfinite(weight)) {
            throw std::runtime_error("n-tuple 权重文件包含非有限值: " + path);
        }
    }
    return result;
}

void NtupleWeights::save(const std::string& path) const {
    if (weights_.size() != kNtupleWeightCount) {
        throw std::runtime_error("n-tuple 权重数量不对，无法保存");
    }
    for (const float weight : weights_) {
        if (!std::isfinite(weight)) {
            throw std::runtime_error("n-tuple 权重包含非有限值，拒绝保存");
        }
    }

    std::vector<std::uint8_t> bytes;
    bytes.reserve(kWeightFileSize);
    for (const char byte : kMagic) {
        bytes.push_back(static_cast<std::uint8_t>(byte));
    }
    append_u32(bytes, kVersion);
    append_u32(bytes, static_cast<std::uint32_t>(kNtupleTupleCount));
    append_u32(bytes, static_cast<std::uint32_t>(kNtupleTupleSize));
    append_u32(bytes, static_cast<std::uint32_t>(kNtupleStateCount));
    append_u32(bytes, static_cast<std::uint32_t>(core::Board::kSize));
    for (const NtupleTuple& tuple : tuples_) {
        for (const std::uint8_t cell : tuple.cells) {
            bytes.push_back(cell);
        }
    }
    for (const float weight : weights_) {
        append_float(bytes, weight);
    }
    append_u64(bytes, fnv1a64(bytes.data(), bytes.size()));

    // 用专属临时目录隔离并发写入。写完后用硬链接创建目标，已有同名文件时链接会失败。
    const auto target = std::filesystem::u8path(path);
    const auto staging_dir = std::filesystem::u8path(path + ".tmp");
    const std::filesystem::path staging_file = staging_dir / "ntuple.bin";

    std::error_code error;
    if (!std::filesystem::create_directory(staging_dir, error)) {
        if (error) {
            throw std::runtime_error("无法创建 n-tuple 权重临时目录: " + staging_dir.u8string() +
                                     ": " + error.message());
        }
        throw std::runtime_error("n-tuple 权重临时目录已存在，拒绝覆盖: " + staging_dir.u8string());
    }

    // 只清理自己创建的文件和空目录。
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(staging_file, ignored);
        std::filesystem::remove(staging_dir, ignored);
    };

    {
        std::ofstream output(staging_file, std::ios::binary | std::ios::trunc);
        if (!output) {
            cleanup();
            throw std::runtime_error("无法写入 n-tuple 权重文件: " + path);
        }
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) {
            cleanup();
            throw std::runtime_error("写入 n-tuple 权重文件失败: " + path);
        }
    }

    error.clear();
    std::filesystem::create_hard_link(staging_file, target, error);
    if (error) {
        const std::string reason = error.message();
        const bool target_exists = error == std::errc::file_exists;
        cleanup();
        if (target_exists) {
            throw std::runtime_error("n-tuple 权重文件已存在，拒绝覆盖: " + path);
        }
        throw std::runtime_error("发布 n-tuple 权重文件失败: " + path + ": " + reason);
    }
    cleanup();
}

const std::array<NtupleTuple, kNtupleTupleCount>& NtupleWeights::tuples() const noexcept {
    return tuples_;
}

const std::vector<float>& NtupleWeights::weights() const noexcept {
    return weights_;
}

std::vector<float>& NtupleWeights::weights() noexcept {
    return weights_;
}

std::array<std::size_t, kNtupleTupleCount> NtupleWeights::active_indices(
    const core::GameState& state) const {
    const auto cells = canonical_cells(state);
    std::array<std::size_t, kNtupleTupleCount> indices{};
    for (std::size_t i = 0; i < tuples_.size(); ++i) {
        indices[i] = tuple_index(tuples_[i], cells);
    }
    return indices;
}

double NtupleWeights::value(const core::GameState& state, core::Side perspective) const {
    if (state.winner != core::Side::None) {
        return state.winner == perspective ? 1.0 : 0.0;
    }
    const core::Side mover = state.current_side;
    if (mover == core::Side::None || perspective == core::Side::None) {
        return 0.5;
    }

    const auto indices = active_indices(state);
    double sum = 0.0;
    for (std::size_t i = 0; i < indices.size(); ++i) {
        sum += static_cast<double>(
            weights_[static_cast<std::size_t>(i) * static_cast<std::size_t>(kNtupleTableSize) +
                     indices[i]]);
    }
    const double mover_value = sigmoid(sum);
    return perspective == mover ? mover_value : 1.0 - mover_value;
}

std::string default_ntuple_weights_path() {
#ifdef _MSC_VER
    // 只读环境变量并立即复制到 string，不保存 getenv 返回的指针。
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
#ifdef _WIN32
    const wchar_t* env = _wgetenv(L"EINSTEIN_NTUPLE_WEIGHTS");
#else
    const char* env = std::getenv("EINSTEIN_NTUPLE_WEIGHTS");
#endif
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (env != nullptr && env[0] != '\0') {
        return std::filesystem::path(env).u8string();
    }

    for (const char* prefix : {"", "../", "../../", "../../../"}) {
        const std::string candidate = std::string(prefix) + kDefaultWeightsPath;
        std::ifstream input(candidate, std::ios::binary);
        if (input) {
            return candidate;
        }
    }
    return kDefaultWeightsPath;
}

const NtupleWeights& cached_ntuple_weights(const std::string& path) {
    // 配对赛中双方可能各用一份权重。保留最近用过的两份，避免每次换手都重新读盘。
    struct CacheEntry {
        std::filesystem::path file;
        std::filesystem::file_time_type modified{};
        NtupleWeights weights;
    };
    thread_local std::array<std::optional<CacheEntry>, 2> cache;
    thread_local std::size_t next = 0;

    const auto file = std::filesystem::absolute(std::filesystem::u8path(path));
    std::error_code ec;
    const auto modified = std::filesystem::last_write_time(file, ec);
    for (std::size_t i = 0; i < cache.size(); ++i) {
        auto& entry = cache[i];
        if (entry && entry->file == file) {
            if (ec || entry->modified != modified) {
                entry->weights = NtupleWeights::load(path);
                entry->modified = modified;
            }
            next = 1 - i;
            return entry->weights;
        }
    }

    auto& entry = cache[next];
    entry = CacheEntry{file, modified, NtupleWeights::load(path)};
    next = 1 - next;
    return entry->weights;
}

}  // namespace ai::detail
