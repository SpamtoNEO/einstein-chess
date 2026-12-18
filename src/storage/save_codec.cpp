/// @file src/storage/save_codec.cpp
/// @brief 编解码起始局面和对手配置，数值在窄化前检查。

#include "save_codec.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>

#include "ai/ai.h"
#include "ai/opponent.h"

namespace storage::detail {
namespace {

constexpr int kNoDice = -1;

int parse_checked(const std::string& token, const std::string& label) {
    int value{};
    const auto end = token.data() + token.size();
    const auto result = std::from_chars(token.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || (value == 0 && token.front() == '-')) {
        throw std::runtime_error("反序列化失败: " + label + " 不是有效的整数");
    }
    return value;
}

}  // namespace

std::string encode_opponent(const ai::PlayerConfig& config) {
    ai::validate_opponent(config);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << ai::search_token(config.search);
    if (ai::supports_endgame(config.search)) {
        out << ' ' << ai::eval_token(config.eval) << ' ' << config.use_endgame_table;
        if (config.search == ai::SearchKind::Expectiminimax) {
            const auto& search = config.expectiminimax;
            out << ' ' << search.max_depth << ' ' << search.min_depth << ' ' << search.node_budget
                << ' ' << search.time_budget_ms;
        } else if (config.search == ai::SearchKind::Mcts) {
            const auto& mcts = config.mcts;
            out << ' ' << mcts.playouts << ' ' << mcts.leaf_search_depth << ' '
                << std::setprecision(std::numeric_limits<double>::max_digits10) << mcts.exploration;
        } else {
            out << ' ' << config.graph.max_nodes;
        }
        if (config.eval == ai::EvalKind::Ntuple) {
            out << ' ' << std::quoted(config.weights_path);
        }
    }
    return out.str();
}

ai::PlayerConfig decode_opponent(const std::string& data) {
    std::istringstream row(data);
    row.imbue(std::locale::classic());
    const auto token = [&]() {
        std::string value;
        if (!(row >> value)) {
            throw std::runtime_error("反序列化失败: 对手参数不足");
        }
        return value;
    };
    const auto search = ai::parse_search_token(token());
    if (!search) {
        throw std::runtime_error("反序列化失败: 未知的搜索算法");
    }
    ai::PlayerConfig config{*search};
    if (ai::supports_endgame(*search)) {
        const auto eval = ai::parse_eval_token(token());
        const auto endgame = token();
        if (!eval || (endgame != "0" && endgame != "1")) {
            throw std::runtime_error("反序列化失败: 评估方法或四子表开关无效");
        }
        config.eval = *eval;
        config.use_endgame_table = endgame == "1";
        if (*search == ai::SearchKind::Expectiminimax) {
            auto& options = config.expectiminimax;
            options.max_depth = parse_checked(token(), "最大深度");
            options.min_depth = parse_checked(token(), "起始深度");
            options.node_budget = parse_checked(token(), "节点预算");
            options.time_budget_ms = parse_checked(token(), "每步限时");
        } else if (*search == ai::SearchKind::Mcts) {
            config.mcts.playouts = parse_checked(token(), "模拟次数");
            config.mcts.leaf_search_depth = parse_checked(token(), "叶节点补搜");
            const auto value = token();
            const auto* end = value.data() + value.size();
            const auto result = std::from_chars(value.data(), end, config.mcts.exploration);
            if (result.ec != std::errc{} || result.ptr != end) {
                throw std::runtime_error("反序列化失败: 探索系数无效");
            }
        } else {
            config.graph.max_nodes = parse_checked(token(), "图节点上限");
        }
        if (*eval == ai::EvalKind::Ntuple) {
            row >> std::ws;
            if (row.peek() != '"' || !(row >> std::quoted(config.weights_path))) {
                throw std::runtime_error("反序列化失败: 缺少带引号的权重路径");
            }
        }
    }
    if (std::string extra; row >> extra) {
        throw std::runtime_error("反序列化失败: 对手参数有多余内容");
    }
    try {
        ai::validate_opponent(config);
        return config;
    } catch (const std::invalid_argument& e) {
        throw std::runtime_error(std::string("反序列化失败: ") + e.what());
    }
}

std::string encode_start(const core::GameState& state) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    // 第一行：标量头部，空格分隔，顺序见 `docs/SAVE_FORMAT.md`。
    oss << static_cast<int>(state.player1_side) << ' ' << static_cast<int>(state.current_side)
        << ' ' << state.phase_code() << ' ' << state.current_dice.value_or(kNoDice) << ' '
        << static_cast<int>(state.winner) << ' ' << static_cast<int>(state.player1_ready) << ' '
        << static_cast<int>(state.player2_ready) << '\n';

    // 第二行：只有棋盘，格间一个空格、行尾不留空格。
    bool first_cell = true;
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            if (!first_cell) {
                oss << ' ';
            }
            first_cell = false;

            const auto& piece = state.board.at({x, y});
            int val = 0;
            if (piece.side == core::Side::Red) {
                val = piece.id;
            } else if (piece.side == core::Side::Blue) {
                // 取负号表示蓝方；棋子编号本身始终为正，不会与红方混淆。
                val = -piece.id;
            }
            oss << val;
        }
    }
    return oss.str();
}

core::GameState decode_start(const std::string& data) {
    std::istringstream iss(data);
    core::GameState state;

    // 第一步：第一行的标量必须全部到位。按行取 token，
    // 缺字段不会吃掉第二行的棋盘格，多出来的字段也能单独报出来。
    constexpr std::array<const char*, 7> kMetadataNames{
        "player1_side", "current_side",  "phase",        "dice",
        "winner",       "player1_ready", "player2_ready"};

    std::string header_line;
    if (!std::getline(iss, header_line)) {
        throw std::runtime_error("反序列化失败: 缺少头部行");
    }
    std::istringstream header_stream(header_line);
    std::array<int, kMetadataNames.size()> metadata{};
    for (std::size_t i = 0; i < metadata.size(); ++i) {
        std::string token;
        if (!(header_stream >> token)) {
            throw std::runtime_error("反序列化失败: 头部字段数量不足");
        }
        metadata[i] = parse_checked(token, kMetadataNames[i]);
    }
    if (std::string extra; header_stream >> extra) {
        throw std::runtime_error("反序列化失败: 头部字段之后还有额外内容");
    }
    const int p1_side = metadata[0];
    const int cur_side = metadata[1];
    const int phase = metadata[2];
    const int dice = metadata[3];
    const int winner = metadata[4];
    const int p1_ready = metadata[5];
    const int p2_ready = metadata[6];

    // ready 只接受 0/1。其他整数转 bool 虽然"能转"（非零即真），
    // 但出现这类值本身就说明数据已经损坏。
    if ((p1_ready != 0 && p1_ready != 1) || (p2_ready != 0 && p2_ready != 1)) {
        throw std::runtime_error("反序列化失败: ready 字段不是 0 或 1");
    }

    // 枚举按底层整数写盘，读回时必须先确认落在合法区间再转型：直接 static_cast 会把
    // 257 窄化成 1（Side 的底层类型是 uint8_t），让损坏的存档冒充成合法局面。
    const auto checked_side = [](int raw, const char* field) {
        if (raw < 0 || raw > 2) {
            throw std::runtime_error(std::string("反序列化失败: ") + field + " 不是合法的阵营值");
        }
        return static_cast<core::Side>(raw);
    };
    if (dice != kNoDice && (dice < 1 || dice > core::kDiceFaceCount)) {
        throw std::runtime_error("反序列化失败: 骰子点数 " + std::to_string(dice) + " 越界");
    }

    state.player1_side = checked_side(p1_side, "发起方");
    state.current_side = checked_side(cur_side, "当前行动方");
    if (phase < 0 || phase > static_cast<int>(core::Phase::GameOver)) {
        throw std::runtime_error("反序列化失败: 对局阶段 " + std::to_string(phase) +
                                 " 不在可选范围内");
    }
    state.phase =
        phase == core::kOtherThinkingCode ? core::Phase::Thinking : static_cast<core::Phase>(phase);
    if (state.phase_code() != phase) {
        throw std::runtime_error("反序列化失败: 思考方与当前行棋方不一致");
    }
    state.winner = checked_side(winner, "胜者");
    state.player1_ready = static_cast<bool>(p1_ready);
    state.player2_ready = static_cast<bool>(p2_ready);

    // kNoDice 还原成"无骰子"（optional 保持为空），而不是写回 -1。
    if (dice != kNoDice) {
        state.current_dice = dice;
    }

    // 第二步：第二行必须是完整棋盘，多一个少一个都按损坏拒绝。
    std::string board_line;
    if (!std::getline(iss, board_line)) {
        throw std::runtime_error("反序列化失败: 缺少棋盘行");
    }
    std::istringstream board_stream(board_line);
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const std::string label =
                "棋盘格 (" + std::to_string(x) + ", " + std::to_string(y) + ")";
            std::string token;
            if (!(board_stream >> token)) {
                throw std::runtime_error("反序列化失败: " + label + " 缺失");
            }
            const int val = parse_checked(token, label);
            if (val < -core::Board::kPiecesPerSide || val > core::Board::kPiecesPerSide) {
                throw std::runtime_error("反序列化失败: " + label + " 的编号超出 -" +
                                         std::to_string(core::Board::kPiecesPerSide) + ".." +
                                         std::to_string(core::Board::kPiecesPerSide));
            }

            if (val > 0) {
                state.board.at({x, y}) = {core::Side::Red, val};
            } else if (val < 0) {
                // 蓝方用 -val 还原出正数编号。
                state.board.at({x, y}) = {core::Side::Blue, -val};
            } else {
                state.board.at({x, y}) = {core::Side::None, 0};
            }
        }
    }
    if (std::string extra; board_stream >> extra) {
        throw std::runtime_error("反序列化失败: 棋盘行还有额外内容");
    }
    if (std::string extra; iss >> extra) {
        throw std::runtime_error("反序列化失败: 起始局面末尾有多余内容");
    }
    return state;
}

}  // namespace storage::detail
