/// @file tools/endgame_build.cpp
/// @brief 离线穷举四子及以下的非终局，生成三种搜索共用的掷骰前胜率表。

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ai/endgame.h"
#include "ai/fnv1a.h"
#include "core/rules.h"
#include "parse/console_main.h"

namespace {

using ai::detail::endgame::kPieceLimit;
using ai::detail::endgame::Table;
using ai::detail::endgame::TeamKey;

constexpr int kGoal = core::Board::kCellCount - 1;
constexpr int kPieces = core::Board::kPiecesPerSide;
static_assert(core::kDiceFaceCount == 6);

// 每手至少减少一格到目标的曼哈顿距离，吃子也不会增加总距离。四子最多再走 32 手，
// 用 6^32 作公分母就能全程算整数。分子拆成高位和低 32 位，两个部分各自留出六项相加的余量。
using Numerator = std::pair<std::uint64_t, std::uint64_t>;
constexpr std::uint64_t kBase = 1ULL << 32;
constexpr Numerator kOne = [] {
    std::uint64_t high = 1;
    for (int i = 0; i < 32; ++i) {
        high *= 3;
    }
    return Numerator{high, 0};
}();

Numerator complement(Numerator value) {
    if (value.second == 0) {
        return {kOne.first - value.first, 0};
    }
    return {kOne.first - value.first - 1, kBase - value.second};
}

Numerator average(Numerator sum) {
    const auto high = sum.first + sum.second / kBase;
    const auto low = (high % core::kDiceFaceCount) * kBase + sum.second % kBase;
    if (low % core::kDiceFaceCount != 0) {
        throw std::logic_error("掷骰平均值不能精确表示");
    }
    return {high / core::kDiceFaceCount, low / core::kDiceFaceCount};
}

struct NumeratorHash {
    std::size_t operator()(Numerator value) const noexcept {
        return static_cast<std::size_t>(value.first ^ (value.second << 16));
    }
};

// 一方的布置用 (格子序号, 棋子编号) 表示，双方各自朝右下角行棋。
using Layout = std::vector<std::pair<int, int>>;

TeamKey encode(const Layout& layout, bool reflect = false) {
    TeamKey key;
    for (const auto& [square, id] : layout) {
        key.append(square, reflect ? kPieces + 1 - id : id);
    }
    return key;
}

// 单子总能走。多子同时把编号 i 换成 7-i 只会交换骰面，因此只枚举首子编号较小的一半。
void enumerate(std::vector<Layout>& layouts, Layout& current, int count, int start, unsigned used) {
    if (static_cast<int>(current.size()) == count) {
        layouts.push_back(current);
        return;
    }
    const int last_id = count == 1 ? 1 : current.empty() ? kPieces / 2 : kPieces;
    for (int square = start; square < kGoal; ++square) {
        for (int id = 1; id <= last_id; ++id) {
            if ((used & (1u << id)) == 0) {
                current.emplace_back(square, id);
                enumerate(layouts, current, count, square + 1, used | (1u << id));
                current.pop_back();
            }
        }
    }
}

void remove_piece(Layout& layout, int square) {
    const auto it = std::find_if(layout.begin(), layout.end(),
                                 [square](const auto& piece) { return piece.first == square; });
    if (it != layout.end()) {
        layout.erase(it);
    }
}

struct Step {
    int destination;
    std::uint32_t next;
};

// 有效走法只依赖己方棋子。先分别算好移动和被吃后的单方下标，再组合双方。
struct Team {
    int count = 0;
    std::uint32_t mask = 0;
    std::uint32_t rotated = 0;
    std::array<std::uint32_t, core::Board::kCellCount> after_capture{};
    std::array<std::vector<Step>, kPieceLimit - 1> moves;
    std::array<std::array<int, core::rules::kMaxSelectablePieces>, core::kDiceFaceCount> choices{};
};

class Builder {
public:
    Table build();

private:
    Table table_;
    std::vector<Team> teams_;
    std::array<std::vector<std::uint32_t>, kPieceLimit> by_count_;
    std::vector<std::uint32_t> slots_;
    std::unordered_map<Numerator, std::uint32_t, NumeratorHash> ids_;
    std::vector<Numerator> values_{{0, 0}};  // 下标 0 留给尚未求解的局面

    void index_layouts(const std::vector<Layout>& layouts, int count);
    void prepare(const Layout& layout);
    std::uint32_t solve(std::uint32_t mover, std::uint32_t other);
};

void Builder::index_layouts(const std::vector<Layout>& layouts, int count) {
    // 格子组合和编号排列相互独立，查表时只需将两段下标相加。
    std::map<int, std::uint32_t> squares, labels;
    for (const Layout& layout : layouts) {
        const auto key = encode(layout);
        squares.emplace(key.squares, static_cast<std::uint32_t>(squares.size()));
        labels.emplace(key.labels, static_cast<std::uint32_t>(labels.size()));
    }
    const auto start = static_cast<std::uint32_t>(table_.teams.size());
    table_.teams.resize(start + layouts.size());
    auto& group = by_count_[count];
    for (const Layout& layout : layouts) {
        const auto key = encode(layout);
        table_.squares[key.squares] =
            start + squares.at(key.squares) * static_cast<std::uint32_t>(labels.size());
        table_.labels[key.labels] = table_.labels[encode(layout, true).labels] =
            labels.at(key.labels);
        const auto id = table_.team(key);
        table_.teams.at(id).local = static_cast<std::uint32_t>(group.size());
        group.push_back(id);
    }
}

void Builder::prepare(const Layout& layout) {
    const auto key = encode(layout);
    const auto index = table_.team(key);
    auto& team = teams_[index];
    team.count = key.count;
    core::Board board;
    Layout transposed;
    std::array<int, kPieces + 1> position{};
    for (const auto& [square, id] : layout) {
        const core::Pos pos{static_cast<std::size_t>(square / 5),
                            static_cast<std::size_t>(square % 5)};
        board.at(pos) = {core::Side::Red, id};
        transposed.emplace_back(square % 5 * 5 + square / 5, id);
        team.mask |= 1u << square;
        team.rotated |= 1u << (kGoal - square);
    }
    std::sort(transposed.begin(), transposed.end());
    table_.teams[index].transpose = table_.team(encode(transposed));

    team.after_capture.fill(index);
    for (int i = 0; i < team.count; ++i) {
        const auto [square, id] = layout[i];
        position[id] = i + 1;
        Layout rest = layout;
        remove_piece(rest, square);
        team.after_capture[square] = table_.team(encode(rest));
        auto& moves = team.moves[i];
        for (const auto& move : core::rules::collect_legal_moves({board, core::Side::Red, id})) {
            const auto to = static_cast<int>(move.to.x * core::Board::kSize + move.to.y);
            Layout next = rest;
            remove_piece(next, to);  // 可以吃掉己方棋子
            next.emplace_back(to, id);
            std::sort(next.begin(), next.end());
            moves.push_back({to, to == kGoal ? 0u : table_.team(encode(next))});
        }
        // 固定求解顺序，让胜率编号不依赖规则层枚举方向的顺序。
        std::sort(moves.begin(), moves.end(),
                  [](Step a, Step b) { return a.destination < b.destination; });
    }
    for (int dice = 1; dice <= core::kDiceFaceCount; ++dice) {
        const auto ids =
            core::rules::selectable_ids_for(dice, [&](int id) { return position[id] != 0; });
        for (std::size_t i = 0; i < ids.size(); ++i) {
            team.choices[dice - 1][i] = ids[i] < 0 ? 0 : position[ids[i]];
        }
    }
}

std::uint32_t Builder::solve(std::uint32_t mover, std::uint32_t other) {
    const Team& a = teams_[mover];
    const Team& b = teams_[other];
    auto& result = slots_[table_.slot(mover, other, b.count)];
    if (result != 0) {
        return result;
    }

    // 每枚棋子先挑自己的最优方向，再按各骰点从可选棋子中取最大值。
    std::array<Numerator, kPieceLimit> best{};
    for (int i = 0; i < a.count; ++i) {
        for (const auto& move : a.moves[i]) {
            const auto opponent = b.after_capture[kGoal - move.destination];
            if (move.next == 0 || opponent == 0) {
                best[i + 1] = kOne;
                break;
            }
            const auto child = solve(opponent, move.next);
            best[i + 1] = std::max(best[i + 1], complement(values_[child]));
            if (best[i + 1] == kOne) {
                break;
            }
        }
    }
    Numerator sum{};
    for (const auto& [first, second] : a.choices) {
        const auto value = std::max(best[first], best[second]);
        sum.first += value.first;
        sum.second += value.second;
    }
    const auto value = average(sum);
    const auto [it, inserted] = ids_.emplace(value, static_cast<std::uint32_t>(values_.size()));
    if (inserted) {
        values_.push_back(value);
    }
    result = it->second;
    return result;
}

Table Builder::build() {
    table_.teams.resize(1);  // 0 表示这一方已经被吃光
    std::array<std::vector<Layout>, kPieceLimit> layouts;
    Layout current;
    for (int n = 1; n < kPieceLimit; ++n) {
        enumerate(layouts[n], current, n, 0, 0);
        index_layouts(layouts[n], n);
    }
    teams_.resize(table_.teams.size());
    for (int n = 1; n < kPieceLimit; ++n) {
        for (const Layout& layout : layouts[n]) {
            prepare(layout);
            auto& team = table_.teams[table_.team(encode(layout))];
            for (int m = 1; m + n <= kPieceLimit; ++m) {
                team.start[m] = static_cast<std::uint32_t>(slots_.size());
                slots_.resize(slots_.size() + by_count_[m].size());
            }
        }
    }
    for (int n = 1; n < kPieceLimit; ++n) {
        for (int m = 1; m + n <= kPieceLimit; ++m) {
            for (const auto mover : by_count_[n]) {
                for (const auto other : by_count_[m]) {
                    if ((teams_[mover].mask & teams_[other].rotated) == 0) {
                        solve(mover, other);
                    }
                }
            }
        }
    }

    // 去掉格子重叠和镜像重复留下的空位。每 64 个位置保留一个位图和此前的有效项数。
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (i % 64 == 0) {
            table_.prefix.push_back(static_cast<std::uint32_t>(table_.entries.size()));
            table_.occupied.push_back(0);
        }
        if (slots_[i] != 0) {
            table_.occupied.back() |= std::uint64_t{1} << (i % 64);
            table_.entries.push_back(slots_[i]);
        }
    }
    for (const auto& value : values_) {
        const double numerator =
            static_cast<double>(value.first) * kBase + static_cast<double>(value.second);
        table_.probabilities.push_back(numerator / (static_cast<double>(kOne.first) * kBase));
    }
    return std::move(table_);
}

void write_table(const Table& table, const char* path) {
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(std::filesystem::u8path(path), std::ios::binary);
    ai::detail::Fnv1a64 checksum;
    auto write = [&](const void* data, std::size_t size) {
        checksum.update(data, size);
        out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    };
    auto section = [&](const auto& items) {
        const auto size = static_cast<std::uint32_t>(items.size());
        write(&size, sizeof(size));
        write(items.data(), items.size() * sizeof(items[0]));
    };
    write(table.squares.data(), sizeof(table.squares));
    write(table.labels.data(), sizeof(table.labels));
    section(table.teams);
    section(table.occupied);
    section(table.prefix);
    section(table.entries);
    section(table.probabilities);
    out.close();
    if (checksum.value() != ai::detail::endgame::kChecksum) {
        throw std::runtime_error("四子表内容与基准不符");
    }
}

}  // namespace

int run_console(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "用法: einstein_build_endgame <输出文件>\n";
        return 2;
    }
    try {
        const Table table = Builder{}.build();
        write_table(table, argv[1]);
        std::cout << "四子表已生成，共 " << table.entries.size() << " 项\n";
    } catch (const std::exception& error) {
        std::cerr << "生成四子表失败: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
