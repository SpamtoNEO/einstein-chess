/// @file src/ai/endgame.cpp
/// @brief 定位、校验并查询预先生成的四子表。

#include "endgame.h"

#include <bitset>
#include <fstream>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "ai_internal.h"
#include "core/game_detail.h"
#include "fnv1a.h"

namespace ai::detail::endgame {

namespace {

// Botzone 把用户文件挂在工作目录下。本地运行时，切换工作目录不应影响查表。
std::filesystem::path data_root() {
#if defined(_BOTZONE_ONLINE)
    return ".";
#elif defined(_WIN32)
    std::wstring path(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (size == 0 || size >= path.size()) {
        throw std::runtime_error("无法定位程序目录");
    }
    path.resize(size);
    return std::filesystem::path(path).parent_path();
#elif defined(__linux__)
    return std::filesystem::read_symlink("/proc/self/exe").parent_path();
#else
    return std::filesystem::current_path();
#endif
}

}  // namespace

Table load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("无法打开四子表 " + path.u8string());
    }
    const auto invalid = [&] {
        return std::runtime_error("四子表损坏或不匹配 " + path.u8string());
    };
    Fnv1a64 checksum;
    auto read = [&](void* data, std::size_t size) {
        if (!input.read(static_cast<char*>(data), static_cast<std::streamsize>(size))) {
            throw invalid();
        }
        checksum.update(data, size);
    };
    auto section = [&](auto& items, std::uint32_t expected) {
        std::uint32_t count = 0;
        read(&count, sizeof(count));
        if (count != expected) {
            throw invalid();
        }
        items.resize(count);
        read(items.data(), items.size() * sizeof(items[0]));
    };

    // 各段长度来自固定棋规下的枚举结果。先核对再分配，不能按损坏文件里的长度申请内存。
    Table result;
    read(result.squares.data(), sizeof(result.squares));
    read(result.labels.data(), sizeof(result.labels));
    section(result.teams, 125605);
    section(result.occupied, 362001);
    section(result.prefix, static_cast<std::uint32_t>(result.occupied.size()));
    section(result.entries, 9891823);
    section(result.probabilities, 951270);
    if (input.peek() != std::ifstream::traits_type::eof() || checksum.value() != kChecksum) {
        throw invalid();
    }
    return result;
}

const Table& table() {
    static const Table instance = load(data_root() / "data" / "endgame4.bin");
    return instance;
}

double Table::win_rate(const core::GameState& state, core::Side perspective) const {
    if (state.phase != core::Phase::ThrowingDice || state.current_dice ||
        state.winner != core::Side::None || !core::is_playable_side(state.current_side) ||
        !core::is_playable_side(perspective)) {
        throw std::invalid_argument("四子表只接受尚未掷骰的非终局");
    }

    TeamKey red, blue;
    int square_weight = 1;
    int label_weight = 1;
    constexpr int kLastSquare = core::Board::kCellCount - 1;
    for (std::size_t i = 0; i < core::Board::kCellCount; ++i) {
        const auto& piece = state.board.at({i / core::Board::kSize, i % core::Board::kSize});
        if (piece.side == core::Side::None) {
            continue;
        }
        const auto square = static_cast<int>(i);
        if (red.count + blue.count >= kPieceLimit || piece.id < 1 ||
            piece.id > core::Board::kPiecesPerSide ||
            (piece.side == core::Side::Red ? square == kLastSquare : square == 0)) {
            throw std::invalid_argument("局面超出四子表范围");
        }
        if (piece.side == core::Side::Red) {
            red.append(square, piece.id);
        } else {
            // 蓝方旋转 180 度后，扫描顺序相反，依次把棋子放在编码最前面。
            blue.squares += (kLastSquare - square + 1) * square_weight;
            blue.labels += piece.id * label_weight;
            square_weight *= TeamKey::kSquareBase;
            label_weight *= TeamKey::kLabelBase;
            ++blue.count;
        }
    }
    if (red.count == 0 || blue.count == 0) {
        throw std::invalid_argument("四子表需要双方都有棋子");
    }
    const auto index = state.current_side == core::Side::Red
                           ? slot(team(red), team(blue), blue.count)
                           : slot(team(blue), team(red), red.count);
    // 位图前面所有 1 的个数，就是压紧后的下标。
    const auto word = index / 64;
    const auto bit = std::uint64_t{1} << (index % 64);
    const auto mask = occupied.at(word);
    if (!(mask & bit)) {
        throw std::logic_error("四子表缺少当前局面");
    }
    const auto offset = prefix[word] + std::bitset<64>(mask & (bit - 1)).count();
    const double value = probabilities[entries[offset]];
    return perspective == state.current_side ? value : 1.0 - value;
}

core::Move choose_move(const core::GameState& state) {
    const auto moves = core::rules::collect_legal_moves(state.rules_view());
    if (const auto direct = direct_move(state, moves)) {
        return *direct;
    }
    std::vector<ScoredMove> scores;
    scores.reserve(moves.size());
    for (const auto& move : moves) {
        const auto child = core::detail::apply_legal_move_and_settle(state, move);
        scores.push_back({move, table().win_rate(child, state.current_side)});
    }
    return pick_best_move(state, scores);
}

}  // namespace ai::detail::endgame
