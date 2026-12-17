/// @file src/ui/botzone/botzone_protocol.cpp
/// @brief 解析 Botzone 请求、重建局面并调用 AI 决策。

#include "botzone_protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ai/ai.h"
#include "core/board.h"
#include "core/dice.h"
#include "core/game_state.h"
#include "core/types.h"
#include "core/validation.h"

namespace botzone {

namespace {

using json = nlohmann::json;

constexpr std::size_t kMaxRequests = 1024;
constexpr std::size_t kMaxNesting = 64;

// 在递归解析前限制嵌套层数。字符串内的括号不计入深度。
[[nodiscard]] bool nesting_too_deep(std::string_view text, std::size_t limit) {
    std::size_t depth = 0;
    bool in_string = false;
    bool escaped = false;
    for (const char ch : text) {
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                in_string = false;
            }
            continue;
        }
        if (ch == '"') {
            in_string = true;
        } else if (ch == '{' || ch == '[') {
            ++depth;
            if (depth > limit) {
                return true;
            }
        } else if ((ch == '}' || ch == ']') && depth > 0) {
            --depth;
        }
    }
    return false;
}

constexpr int kBotzoneRedPlayer = 0;
constexpr int kBotzoneBluePlayer = 1;
constexpr int kNoPiece = 0;

// 直接 get<int>() 可能把超出范围的大整数截断成合法的棋子编号或骰点。
int checked_json_int(const json& value, std::string_view field_name) {
    const auto invalid = [field_name]() {
        return ProtocolError("字段 " + std::string(field_name) + " 必须是 32 位有符号整数");
    };

    if (value.is_number_unsigned()) {
        const std::uint64_t raw = value.get<std::uint64_t>();
        if (raw > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
            throw invalid();
        }
        return static_cast<int>(raw);
    }

    if (value.is_number_integer()) {
        const std::int64_t raw = value.get<std::int64_t>();
        if (raw < static_cast<std::int64_t>(std::numeric_limits<int>::min()) ||
            raw > static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
            throw invalid();
        }
        return static_cast<int>(raw);
    }

    throw invalid();
}

core::Side resolve_color(const json& request) {
    if (!request.contains("color")) {
        throw ProtocolError("缺少 color 字段");
    }
    switch (checked_json_int(request["color"], "color")) {
        case kBotzoneRedPlayer:
            return core::Side::Red;
        case kBotzoneBluePlayer:
            return core::Side::Blue;
        default:
            throw ProtocolError("color 的阵营取值非法");
    }
}

// 棋盘用正数表示红方编号，负数表示蓝方编号，0 表示空格。
void decode_board(const json& board_json, core::GameState& state) {
    if (!board_json.is_array() || board_json.size() != core::Board::kSize) {
        throw ProtocolError("board 必须恰好有 5 行");
    }

    std::array<std::array<bool, core::Board::kPiecesPerSide + 1>, 2> seen{};
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        const json& row = board_json[x];
        if (!row.is_array() || row.size() != core::Board::kSize) {
            throw ProtocolError("board 的每一行必须恰好有 5 格");
        }

        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const json& cell = row[y];
            int val = checked_json_int(cell, "board cell");

            // 先做范围检查再取绝对值，避免 INT_MIN 取负溢出。
            if (val < -core::Board::kPiecesPerSide || val > core::Board::kPiecesPerSide) {
                throw ProtocolError("board 上的棋子编号非法");
            }

            const int piece_id = (val < 0) ? -val : val;
            if (piece_id != kNoPiece) {
                const std::size_t side_index = (val > 0) ? 0 : 1;
                if (seen[side_index][static_cast<std::size_t>(piece_id)]) {
                    throw ProtocolError("board 上出现同方重复编号");
                }
                seen[side_index][static_cast<std::size_t>(piece_id)] = true;
            }

            if (val > kNoPiece) {
                state.board.at({x, y}) = {core::Side::Red, val};
            } else if (val < kNoPiece) {
                state.board.at({x, y}) = {core::Side::Blue, -val};
            } else {
                state.board.at({x, y}) = {core::Side::None, kNoPiece};
            }
        }
    }
}

// 完整历史和单条请求都借用原 JSON。空历史沿用首次布阵的约定。
const json* current_request(const json& input) {
    if (!input.is_object()) {
        throw ProtocolError("请求必须是 JSON 对象");
    }
    if (!input.contains("requests")) {
        return input.contains("phase") ? &input : nullptr;
    }

    const auto& requests = input["requests"];
    if (!requests.is_array()) {
        throw ProtocolError("requests 必须是数组");
    }
    if (requests.size() > kMaxRequests) {
        throw ProtocolError("requests 超过 " + std::to_string(kMaxRequests) + " 条");
    }
    for (const auto& item : requests) {
        if (!item.is_object()) {
            throw ProtocolError("requests 的每个元素必须是 JSON 对象");
        }
    }
    return requests.empty() ? nullptr : &requests.back();
}

core::GameState decode_state(const json& request) {
    core::GameState state;
    // 发起方只用于补全内部状态，行棋方以当手的 color 为准。
    state.player1_side = core::Side::Red;
    state.current_side = resolve_color(request);
    state.phase = core::Phase::Thinking;
    state.player1_ready = true;
    state.player2_ready = true;

    if (!request.contains("dice")) {
        throw ProtocolError("缺少 dice 字段");
    }
    const int dice = checked_json_int(request["dice"], "dice");
    if (dice < 1 || dice > core::kDiceFaceCount) {
        throw ProtocolError("dice 必须在 1 到 6 之间");
    }
    state.current_dice = dice;

    if (!request.contains("board")) {
        throw ProtocolError("缺少 board 字段");
    }
    decode_board(request["board"], state);

    // 字段合法的棋盘也可能已经分出胜负，不能再交给 AI 走子。
    const auto issues = core::validate_state(state);
    if (!issues.empty()) {
        std::string detail;
        for (const auto& issue : issues) {
            if (!detail.empty()) {
                detail += "；";
            }
            detail += issue.field + ": " + issue.message;
        }
        throw ProtocolError("局面状态不合法：" + detail);
    }

    return state;
}

json layout_response() {
    return json{{"response", {{"layout", ai::decide_layout()}}}};
}

}  // namespace

json empty_response() {
    return json{{"response", json::object()}};
}

json handle_request(const json& input, const ai::PlayerConfig& config, ai::SearchCache* cache) {
    const json* request = current_request(input);
    if (request && request->contains("phase") && !request->at("phase").is_string()) {
        throw ProtocolError("phase 必须是字符串");
    }
    const std::string phase = request ? request->value("phase", "") : "layout";
    if (cache != nullptr && (input.contains("requests") || phase == "layout")) {
        cache->clear();
    }
    if (phase == "layout") {
        return layout_response();
    }
    if (phase != "move") {
        return empty_response();
    }

    const core::Move move = ai::decide_move(decode_state(*request), config, cache);
    json output = empty_response();
    output["response"]["x0"] = static_cast<int>(move.from.x);
    output["response"]["y0"] = static_cast<int>(move.from.y);
    output["response"]["x1"] = static_cast<int>(move.to.x);
    output["response"]["y1"] = static_cast<int>(move.to.y);
    return output;
}

json handle_line(std::string_view line, const ai::PlayerConfig& config, ai::SearchCache* cache) {
    if (line.size() > kMaxFrameBytes) {
        throw ProtocolError("Botzone 输入超过 " + std::to_string(kMaxFrameBytes) + " 字节");
    }
    if (nesting_too_deep(line, kMaxNesting)) {
        throw ProtocolError("Botzone 输入嵌套超过 " + std::to_string(kMaxNesting) + " 层");
    }

    try {
        return handle_request(json::parse(line.begin(), line.end()), config, cache);
    } catch (const json::exception& e) {
        throw ProtocolError(std::string("Botzone JSON 格式非法: ") + e.what());
    }
}

}  // namespace botzone
