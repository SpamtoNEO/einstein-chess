/// @file tests/botzone/botzone_protocol_test.cpp
/// @brief Botzone 协议回归：布阵帧、走子帧与所有非法输入的拒绝路径。
///
/// 不启动子进程，直接调用 botzone::handle_request / handle_line，因此可以精确
/// 断言返回的 JSON 结构，并复用 core 的合法着法枚举检查 AI 的落点。

#include "botzone_protocol.h"

#include <array>
#include <cstddef>
#include <exception>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "test_support.h"

using json = nlohmann::json;
using test_support::expect;

namespace {

/// @brief 把内部局面编码成协议要求的二维数组：正数红方、负数蓝方、0 空格。
json make_board(const core::GameState& state) {
    json board = json::array();
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        json row = json::array();
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            const auto& piece = state.board.at({x, y});
            int value = 0;
            if (piece.side == core::Side::Red) {
                value = piece.id;
            } else if (piece.side == core::Side::Blue) {
                value = -piece.id;
            }
            row.push_back(value);
        }
        board.push_back(row);
    }
    return board;
}

/// @brief 构造一帧 move 请求；color 为空表示请求里不带 color 字段。
json make_move_request(const core::GameState& state, int dice, std::optional<int> color) {
    json item;
    item["phase"] = "move";
    if (color) {
        item["color"] = *color;
    }
    item["dice"] = dice;
    item["board"] = make_board(state);

    json request;
    request["requests"] = json::array();
    request["requests"].push_back(item);
    return request;
}

/// @brief 红方先手的最小局面：红 1 号在 (0,0)，蓝 1 号在 (4,4)。
core::GameState make_red_state(int dice) {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Red;
    state.phase = core::Phase::Thinking;
    state.current_dice = dice;
    state.player1_ready = true;
    state.player2_ready = true;
    state.board.at({0, 0}) = {core::Side::Red, 1};
    state.board.at({4, 4}) = {core::Side::Blue, 1};
    return state;
}

/// @brief 蓝方行棋的最小局面：蓝 1 号在 (4,4)，红 1 号在 (0,0)。
core::GameState make_blue_state(int dice) {
    core::GameState state;
    state.player1_side = core::Side::Red;
    state.current_side = core::Side::Blue;
    state.phase = core::Phase::Thinking;
    state.current_dice = dice;
    state.player1_ready = true;
    state.player2_ready = true;
    state.board.at({0, 0}) = {core::Side::Red, 1};
    state.board.at({4, 4}) = {core::Side::Blue, 1};
    return state;
}

/// @brief 判断响应里的 layout 是否是 1~6 的一个排列。
bool is_layout_permutation(const json& layout) {
    if (!layout.is_array() || layout.size() != 6) {
        return false;
    }
    std::array<bool, 7> seen{};
    for (const auto& value : layout) {
        if (!value.is_number_integer()) {
            return false;
        }
        const int id = value.get<int>();
        if (id < 1 || id > 6 || seen[static_cast<std::size_t>(id)]) {
            return false;
        }
        seen[static_cast<std::size_t>(id)] = true;
    }
    return true;
}

/// @brief 检查 AI 给出的坐标是不是该局面下的一步合法着法。
bool is_legal_move(const core::GameState& state, int x0, int y0, int x1, int y1) {
    for (const auto& move : core::rules::collect_legal_moves(state.rules_view())) {
        if (static_cast<int>(move.from.x) == x0 && static_cast<int>(move.from.y) == y0 &&
            static_cast<int>(move.to.x) == x1 && static_cast<int>(move.to.y) == y1) {
            return true;
        }
    }
    return false;
}

/// @brief 协议错误统一用异常报告，测试只关心“有没有抛”。
template <typename Fn>
bool throws_exception(Fn&& fn) {
    try {
        fn();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

/// @brief 非法请求必须抛 ProtocolError，而不是笼统的 std::runtime_error。
template <typename Fn>
bool throws_protocol_error(Fn&& fn) {
    try {
        fn();
    } catch (const botzone::ProtocolError&) {
        return true;
    } catch (const std::exception&) {
        return false;
    }
    return false;
}

/// @brief 从 response 中取出四个坐标；缺字段或类型不符时 complete 为 false。
struct MoveReply {
    int x0 = -1;
    int y0 = -1;
    int x1 = -1;
    int y1 = -1;
    bool complete = false;
};

MoveReply read_move_reply(const json& response) {
    const json& inner = response.at("response");
    MoveReply reply;
    for (const char* key : {"x0", "y0", "x1", "y1"}) {
        if (!inner.contains(key) || !inner[key].is_number_integer()) {
            return reply;
        }
    }
    reply.x0 = inner["x0"].get<int>();
    reply.y0 = inner["y0"].get<int>();
    reply.x1 = inner["x1"].get<int>();
    reply.y1 = inner["y1"].get<int>();
    reply.complete = true;
    return reply;
}

void expect_rejected(const json& request, std::string_view message) {
    expect(throws_protocol_error(
               [&] { [[maybe_unused]] const auto& ignored = botzone::handle_request(request); }),
           message);
}

// 每次在一份新建的合法请求上只改一个字段，避免上一个错误掩盖这次的检查。
void expect_bad_field(const char* name, const json& value, std::string_view message) {
    auto request = make_move_request(make_red_state(1), 1, 0);
    request["requests"][0][name] = value;
    expect_rejected(request, message);
}

void check_layout_requests() {
    const auto check = [](const json& request, std::string_view message) {
        const auto response = botzone::handle_request(request);
        expect(is_layout_permutation(response.at("response").at("layout")), message);
    };
    check(json::object(), "缺少 requests 时返回布阵排列");
    check({{"requests", json::array()}}, "requests 为空时返回布阵排列");
    check({{"requests", json::array({json{{"phase", "layout"}}})}}, "layout 阶段返回布阵排列");
}

void check_unknown_phase() {
    const json unknown = {{"requests", json::array({json{{"phase", "unknown"}}})}};
    const json missing = {{"requests", json::array({json::object()})}};
    expect(botzone::handle_request(unknown).at("response").empty(), "未知阶段返回空 response");
    expect(botzone::handle_request(missing).at("response").empty(), "缺少阶段返回空 response");
}

void check_red_move() {
    // 红方走子：color=0，返回的起点必须是红 1 号所在的 (0,0)，终点合法。
    const core::GameState state = make_red_state(3);
    const MoveReply reply =
        read_move_reply(botzone::handle_request(make_move_request(state, 3, 0)));
    expect(reply.complete, "红方响应包含四个坐标");
    expect(reply.x0 == 0 && reply.y0 == 0, "红方从红子出发");
    expect(is_legal_move(state, reply.x0, reply.y0, reply.x1, reply.y1), "红方落点合法");
}

void check_blue_move() {
    // 蓝方走子：color=1，起点必须是蓝 1 号所在的 (4,4)。
    const core::GameState state = make_blue_state(1);
    const MoveReply reply =
        read_move_reply(botzone::handle_request(make_move_request(state, 1, 1)));
    expect(reply.complete, "蓝方响应包含四个坐标");
    expect(reply.x0 == 4 && reply.y0 == 4, "蓝方从蓝子出发");
    expect(is_legal_move(state, reply.x0, reply.y0, reply.x1, reply.y1), "蓝方落点合法");
}

void check_color() {
    auto missing = make_move_request(make_red_state(1), 1, std::nullopt);
    expect_rejected(missing, "缺少 color 被拒绝");
    missing["initdata"] = {{"player", 1}};
    expect_rejected(missing, "initdata 不能替代缺失的 color");
    expect_bad_field("color", 2, "越界 color 被拒绝");
    expect_bad_field("color", "red", "非整数 color 被拒绝");
    // 这两个数截断到 32 位后恰好是合法的红方和蓝方编号。
    expect_bad_field("color", 4294967296LL, "超出 int 范围的 color 被拒绝");
    expect_bad_field("color", 4294967297LL, "超出 int 范围的 color 不被截断成有效阵营");
}

void check_dice() {
    auto missing = make_move_request(make_red_state(1), 1, 0);
    missing["requests"][0].erase("dice");
    expect_rejected(missing, "缺少 dice 被拒绝");
    expect_bad_field("dice", 0, "骰点 0 被拒绝");
    expect_bad_field("dice", 7, "越界骰点被拒绝");
    expect_bad_field("dice", 4294967297LL, "超出 int 范围的骰点被拒绝");
    expect_bad_field("dice", -1, "负骰点被拒绝");
    expect_bad_field("dice", 1.5, "浮点骰点被拒绝");
}

void check_board_pieces() {
    const auto state = make_red_state(1);
    auto missing = make_move_request(state, 1, 0);
    missing["requests"][0].erase("board");
    expect_rejected(missing, "缺少 board 被拒绝");
    expect_bad_field("board", 42, "board 不是数组被拒绝");

    auto out_of_range = make_board(state);
    out_of_range[0][0] = 7;
    expect_bad_field("board", out_of_range, "编号大于 6 被拒绝");
    auto duplicate = make_board(state);
    duplicate[0][1] = 1;
    expect_bad_field("board", duplicate, "红方重复编号被拒绝");

    // 双方各有一枚 1 号时，红蓝两方的编号相同也合法。
    expect(!throws_exception([&] {
        [[maybe_unused]] const auto& ignored =
            botzone::handle_request(make_move_request(state, 1, 0));
    }),
           "两方各有一枚同号棋子被接受");
    auto no_blue = make_board(state);
    no_blue[4][4] = 0;
    expect_bad_field("board", no_blue, "语义非法的棋盘被拒绝");
}

void check_frame_limits() {
    // 入口层：非法 JSON 文本必须抛异常，交给 main 兜底为空 response。
    expect(throws_protocol_error(
               [] { [[maybe_unused]] const auto& ignored = botzone::handle_line("{"); }),
           "畸形 JSON 行是协议错误");
    expect(throws_protocol_error([] {
               [[maybe_unused]] const auto& ignored =
                   botzone::handle_line(std::string(botzone::kMaxFrameBytes + 1, ' '));
           }),
           "超长输入行被拒绝");
    {
        const json request = {
            {"phase", "layout"}, {"color", 1}, {"note", std::string("\"") + std::string(200, '[')}};
        expect(!throws_exception([&] {
            [[maybe_unused]] const auto ignored = botzone::handle_line(request.dump());
        }),
               "字符串中的转义引号和括号不增加嵌套层数");
    }
    {
        // 200 层嵌套：括号合法但超过解析深度上限，必须在交给解析器之前拒绝。
        std::string deep;
        for (int i = 0; i < 200; ++i) {
            deep += '[';
        }
        for (int i = 0; i < 200; ++i) {
            deep += ']';
        }
        expect(throws_protocol_error(
                   [&deep] { [[maybe_unused]] const auto& ignored = botzone::handle_line(deep); }),
               "过深嵌套的输入行被拒绝");
    }
    {
        json request;
        request["requests"] = json::array();
        for (int i = 0; i < 1025; ++i) {
            request["requests"].push_back(json::object());
        }
        expect(throws_protocol_error([&request] {
                   [[maybe_unused]] const auto& ignored = botzone::handle_request(request);
               }),
               "超长历史被拒绝");
    }
}

void check_request_structure() {
    expect_rejected(json::array(), "请求不是对象被拒绝");
    expect_rejected({{"requests", 42}}, "requests 不是数组被拒绝");
    expect_rejected({{"requests", json::array({42})}}, "最近一条请求不是对象被拒绝");
    const json layout = {{"phase", "layout"}};
    expect_rejected({{"requests", json::array({42, layout})}}, "历史请求不是对象被拒绝");
    expect_rejected({{"requests", json::array({json{{"phase", 5}}})}}, "phase 不是字符串被拒绝");

    const json empty = botzone::empty_response();
    expect(empty.contains("response") && empty["response"].is_object() && empty["response"].empty(),
           "empty_response 是结构正确的空响应");
}

void check_board_shape() {
    const auto state = make_red_state(1);
    auto short_board = make_board(state);
    short_board.erase(short_board.begin());
    expect_bad_field("board", short_board, "4 行棋盘被拒绝");
    auto short_row = make_board(state);
    short_row[0].erase(short_row[0].begin());
    expect_bad_field("board", short_row, "4 列棋盘行被拒绝");
    auto invalid_row = make_board(state);
    invalid_row[0] = 42;
    expect_bad_field("board", invalid_row, "棋盘行不是数组被拒绝");
    auto invalid_cell = make_board(state);
    invalid_cell[0][0] = "red";
    expect_bad_field("board", invalid_cell, "格子不是整数被拒绝");
    auto long_board = make_board(state);
    const auto extra_row = long_board[0];
    long_board.push_back(extra_row);
    expect_bad_field("board", long_board, "6 行棋盘被拒绝");
    auto long_row = make_board(state);
    long_row[0].push_back(0);
    expect_bad_field("board", long_row, "6 列棋盘行被拒绝");
}

void check_numeric_fields() {
    auto board = make_board(make_red_state(1));
    board[0][0] = 4294967297LL;
    expect_bad_field("board", board, "超出 int 范围的格子不被截断成合法棋子");
    board[0][0] = 1.5;
    expect_bad_field("board", board, "浮点格子被拒绝");
    board[0][0] = -7;
    expect_bad_field("board", board, "负数编号越界被拒绝");
    expect_bad_field("dice", "3", "非整数 dice 被拒绝");
}

void check_single_turn() {
    // 长时运行只收到当前请求，仍须校验字段并使用这一手的棋盘。
    const core::GameState state = make_red_state(1);
    const json turn = make_move_request(state, 1, 0).at("requests").back();
    const json history = {{"requests", json::array({json{{"phase", "layout"}}, turn})}};
    const json reply = botzone::handle_request(history);
    expect(read_move_reply(reply).complete, "从历史最后一条请求决定走法");
    expect(botzone::handle_line(turn.dump()) == reply, "单条请求与完整历史返回相同走法");
    expect(throws_protocol_error([] {
               [[maybe_unused]] const json ignored =
                   botzone::handle_line(R"({"phase":"move","color":0,"dice":1})");
           }),
           "单条走子请求缺少棋盘时拒绝决策");
}

void check_cross_turn_cache() {
    // 先搜五层，再沿其中一个分支走两手，下一轮可以复用余下三层。
    auto state = make_red_state(1);
    state.board.at({0, 0}) = {};
    state.board.at({4, 4}) = {};
    state.board.at({1, 1}) = {core::Side::Red, 1};
    state.board.at({1, 3}) = {core::Side::Blue, 1};
    const json first = make_move_request(state, 1, 0);
    state.board.at({1, 1}) = {};
    state.board.at({1, 3}) = {};
    state.board.at({2, 2}) = {core::Side::Red, 1};
    state.board.at({1, 2}) = {core::Side::Blue, 1};
    const json history = make_move_request(state, 1, 0);
    const json turn = history.at("requests").back();

    ai::SearchCache cache;
    ai::PlayerConfig config;
    config.use_endgame_table = false;
    config.expectiminimax.max_depth = 5;
    const auto prepare = [&] {
        [[maybe_unused]] const auto ignored = botzone::handle_request(first, config, &cache);
    };
    auto limited = config;
    limited.expectiminimax.min_depth = limited.expectiminimax.max_depth = 3;
    // 双方都差两步进角，红方必须先斜走。无缓存时第一步都算不完，有缓存时三步都能查到。
    const json best = botzone::handle_request(turn, limited);
    const auto reply = read_move_reply(best);
    expect(reply.complete && reply.x1 == 3 && reply.y1 == 3, "完整搜索选中两手进角的斜走");
    limited.expectiminimax.node_budget = 4;
    const json cold = botzone::handle_request(turn, limited);
    expect(cold != best, "测试局面能区分预算耗尽和完整搜索");
    prepare();
    expect(botzone::handle_line(turn.dump(), limited, &cache) == best,
           "长时运行复用上一手已算完的子树");
    expect(botzone::handle_request(history, limited, &cache) == cold, "完整历史重新开始搜索");
    prepare();
    [[maybe_unused]] const auto ignored =
        botzone::handle_line(R"({"phase":"layout"})", config, &cache);
    expect(botzone::handle_request(turn, limited, &cache) == cold, "重新布阵后不沿用上局结果");
}

}  // namespace

int main() {
    check_layout_requests();
    check_unknown_phase();
    check_red_move();
    check_blue_move();
    check_color();
    check_dice();
    check_board_pieces();
    check_frame_limits();
    check_request_structure();
    check_board_shape();
    check_numeric_fields();
    check_single_turn();
    check_cross_turn_cache();
    return test_support::finish();
}
