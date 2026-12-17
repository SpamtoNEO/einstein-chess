/// @file src/storage/save_manager.cpp
/// @brief 存档格式的序列化与反序列化，以及 saves 表的读写。
///
/// 写库前拒绝非法档位与不自洽局面，读档后再交给 `core::validate_state` 统一
/// 校验；领域规则只在 core 维护一份，storage 只守住格式边界。

#include "save_manager.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "core/board.h"
#include "core/dice.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/types.h"
#include "core/validation.h"
#include "sqlite_wrapper.h"

namespace storage {

namespace {

/// @brief “当前无骰子”的占位值；-1 与合法点数 1..kDiceFaceCount 不重叠。
constexpr int kNoDice = -1;

/// @brief 存档库结构版本，写进 PRAGMA user_version。
/// @note 预设和自定义对手共用同一张表，按每条存档自己的对手字段区分。
constexpr int kSchemaVersion = 1;

constexpr std::string_view kCustomOpponent = "custom";

/// @brief 存档名上限（字节）。界面只允许 8 个汉字左右，这里留足余量。
constexpr std::size_t kMaxSlotNameLength = 64;

/// @brief 整数 token 的解析结果；区分“不是整数”与“溢出 32 位”两种拒绝原因。
enum class IntParse { Ok, NotInteger, Overflow };

/// @brief 把整段文本解析成 32 位有符号整数，成功时写回 value。
///
/// 比 `operator>>` 严格：必须完整消费整段文本，不接受前导 `+`。失败时流状态
/// 不受影响，调用方可以给出带字段名的错误消息。
[[nodiscard]] IntParse parse_token(std::string_view token, int& value) {
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
    if (ec == std::errc::result_out_of_range) {
        return IntParse::Overflow;
    }
    if (ec != std::errc{} || ptr != token.data() + token.size()) {
        return IntParse::NotInteger;
    }
    return IntParse::Ok;
}

/// @brief 判断 token 是否把 0 写成了负数（`-0`、`-00`）。
///
/// 值上等价于 `0`，但写入端只产出 `0`，出现别的写法说明数据被手改过。
[[nodiscard]] bool is_negative_zero(std::string_view token) {
    return token.size() > 1 && token.front() == '-' &&
           token.find_first_not_of('0', 1) == std::string_view::npos;
}

/// @brief 解析一个整数 token，失败按数据损坏抛出；label 用来定位字段或坐标。
int parse_checked(const std::string& token, const std::string& label) {
    if (is_negative_zero(token)) {
        throw std::runtime_error("反序列化失败: " + label + " 不能写成 -0");
    }
    int value{};
    switch (parse_token(token, value)) {
        case IntParse::Overflow:
            throw std::runtime_error("反序列化失败: " + label + " 溢出 32 位整数");
        case IntParse::NotInteger:
            throw std::runtime_error("反序列化失败: " + label + " 不是整数");
        case IntParse::Ok:
            break;
    }
    return value;
}

/// @brief 无符号整数 token 的解析结果；区分“不是整数”与“溢出 64 位”。
enum class UIntParse { Ok, NotInteger, Overflow };

/// @brief 把整段文本解析成 64 位无符号整数，成功时写回 value。
///
/// 无符号解析不接受前导 `-`，因此 `-1` 会落到 NotInteger；负数零另有专门检查，
/// 目的是给出比“不是整数”更准确的拒绝原因。
[[nodiscard]] UIntParse parse_unsigned_token(std::string_view token, std::uint64_t& value) {
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
    if (ec == std::errc::result_out_of_range) {
        return UIntParse::Overflow;
    }
    if (ec != std::errc{} || ptr != token.data() + token.size()) {
        return UIntParse::NotInteger;
    }
    return UIntParse::Ok;
}

/// @brief 解析一个无符号整数 token，失败按数据损坏抛出；label 用来定位字段。
std::uint64_t parse_checked_unsigned(const std::string& token, const std::string& label,
                                     std::uint64_t max_value) {
    if (is_negative_zero(token)) {
        throw std::runtime_error("反序列化失败: " + label + " 不能写成 -0");
    }
    std::uint64_t value{};
    switch (parse_unsigned_token(token, value)) {
        case UIntParse::Overflow:
            throw std::runtime_error("反序列化失败: " + label + " 超出 64 位无符号整数");
        case UIntParse::NotInteger:
            throw std::runtime_error("反序列化失败: " + label + " 不是整数");
        case UIntParse::Ok:
            break;
    }
    if (value > max_value) {
        throw std::runtime_error("反序列化失败: " + label + " 超出 0.." +
                                 std::to_string(max_value));
    }
    return value;
}

// 自定义对手的第三行只记录当前算法用到的字段。权重文件可包含空格和反斜杠。
void write_custom(std::ostream& out, const ai::PlayerConfig& config) {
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
    out << '\n';
}

ai::Opponent read_custom(std::istream& in) {
    std::string line;
    if (!std::getline(in, line)) {
        throw std::runtime_error("反序列化失败: 缺少自定义对手参数");
    }
    std::istringstream row(line);
    const auto token = [&]() {
        std::string value;
        if (!(row >> value)) {
            throw std::runtime_error("反序列化失败: 自定义对手参数不足");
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
        throw std::runtime_error("反序列化失败: 自定义对手参数有多余内容");
    }
    try {
        return ai::Opponent(std::move(config));
    } catch (const std::invalid_argument& e) {
        throw std::runtime_error(std::string("反序列化失败: ") + e.what());
    }
}

// 预设存档只有头部和棋盘两行。自定义存档额外保存一行参数。
[[nodiscard]] std::string serialize(const core::GameState& state, const ai::Opponent& opponent,
                                    core::RngState rng) {
    // 写库前先校验档位与局面：非法档位不能写进数据库，否则会在读档时才暴露，
    // 还可能覆盖掉同名槽位里的好档。
    const auto level = opponent.level();
    if (level && !ai::is_valid_level(*level)) {
        throw std::invalid_argument("非法的 AI 档位: " + std::to_string(static_cast<int>(*level)));
    }
    if (state.phase == core::Phase::LayOut) {
        throw std::invalid_argument("布阵阶段的对局不能存档");
    }

    const std::vector<core::StateIssue> issues = core::validate_state(state);
    if (!issues.empty()) {
        throw std::invalid_argument("局面状态不合法: " + issues.front().field + ": " +
                                    issues.front().message);
    }

    // 随机流是读档续玩的一部分：种子或已掷次数超出范围，说明调用方传错了。
    if (rng.rolls > core::kMaxRollCount) {
        throw std::invalid_argument("已掷次数超出 0.." + std::to_string(core::kMaxRollCount));
    }

    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    // 第一行：标量头部，空格分隔，顺序见 `docs/SAVE_FORMAT.md`。
    oss << static_cast<int>(state.player1_side) << ' ' << static_cast<int>(state.current_side)
        << ' ' << state.phase_code() << ' ' << state.current_dice.value_or(kNoDice) << ' '
        << static_cast<int>(state.winner) << ' ' << static_cast<int>(state.player1_ready) << ' '
        << static_cast<int>(state.player2_ready) << ' ';
    if (level) {
        oss << static_cast<int>(*level);
    } else {
        oss << kCustomOpponent;
    }
    oss << ' ' << rng.seed << ' ' << rng.rolls << '\n';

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
    oss << '\n';
    if (!level) {
        write_custom(oss, opponent.config());
    }
    return oss.str();
}

// 只负责把文本安全地还原成字段，领域合法性交给 core::validate_state，避免两处漂移；
// 这里只守住 validate_state 看不到的格式边界：整数 token 的格式（溢出、负数零）、
// 棋盘格范围（防止 -INT_MIN 溢出）、ready 的窄化、档位/种子/已掷次数的必填与范围，
// 以及完整记录之后不能有额外内容。
SavedGame deserialize(const std::string& data) {
    std::istringstream iss(data);
    core::GameState state;

    // 第一步：第一行的标量必须全部到位。按行取 token，
    // 缺字段不会吃掉第二行的棋盘格，多出来的字段也能单独报出来。
    constexpr std::array<const char*, 7> kMetadataNames{
        "player1_side", "current_side",  "phase",        "dice",
        "winner",       "player1_ready", "player2_ready"};
    constexpr std::array<const char*, 3> kHeaderTailNames{"AI 档位", "随机种子", "已掷次数"};

    std::string header_line;
    if (!std::getline(iss, header_line)) {
        throw std::runtime_error("反序列化失败: 缺少头部行");
    }
    std::istringstream header_stream(header_line);

    std::array<std::string, kMetadataNames.size()> metadata_tokens;
    for (auto& token : metadata_tokens) {
        if (!(header_stream >> token)) {
            throw std::runtime_error("反序列化失败: 头部字段数量不足");
        }
    }
    std::array<std::string, kHeaderTailNames.size()> header_tail_tokens;
    for (std::size_t i = 0; i < header_tail_tokens.size(); ++i) {
        if (!(header_stream >> header_tail_tokens[i])) {
            throw std::runtime_error("反序列化失败: 缺少" + std::string(kHeaderTailNames[i]));
        }
    }
    if (std::string extra; header_stream >> extra) {
        throw std::runtime_error("反序列化失败: 头部字段之后还有额外内容");
    }

    std::array<int, kMetadataNames.size()> metadata{};
    for (std::size_t i = 0; i < metadata.size(); ++i) {
        metadata[i] =
            parse_checked(metadata_tokens[i], std::string("元数据字段 ") + kMetadataNames[i]);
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

    // 头部最后三个标量：AI 档位、随机种子、已掷次数，三个都必填。
    // 先按整数验范围再窄化：Level 的底层类型是 uint8_t，直接转换会让 257 变成 1。
    std::optional<ai::Level> level;
    if (header_tail_tokens[0] != kCustomOpponent) {
        const int level_int = parse_checked(header_tail_tokens[0], "AI 档位");
        level = static_cast<ai::Level>(level_int);
        if (static_cast<int>(*level) != level_int || !ai::is_valid_level(*level)) {
            throw std::runtime_error("反序列化失败: AI 档位 " + std::to_string(level_int) +
                                     " 不在可选范围内");
        }
    }
    const std::uint32_t seed = static_cast<std::uint32_t>(parse_checked_unsigned(
        header_tail_tokens[1], "随机种子", std::numeric_limits<std::uint32_t>::max()));
    const std::uint64_t rolls =
        parse_checked_unsigned(header_tail_tokens[2], "已掷次数", core::kMaxRollCount);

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
    auto opponent = level ? ai::Opponent(*level) : read_custom(iss);
    if (std::string extra_line; iss >> extra_line) {
        throw std::runtime_error("反序列化失败: 存档末尾还有额外内容");
    }

    // 字段都还原后统一交给 validate_state 做状态机校验，这里不重复检查阶段与骰子的关系。
    const std::vector<core::StateIssue> issues = core::validate_state(state);
    if (!issues.empty()) {
        throw std::runtime_error("反序列化失败: " + issues.front().field + ": " +
                                 issues.front().message);
    }

    // 布阵阶段没有可恢复的界面流程：读回后既不能继续布阵，也不能直接走子，
    // 因此统一在存档边界拒绝，而不是让 GUI/CLI 各自处理半截状态。
    if (state.phase == core::Phase::LayOut) {
        throw std::runtime_error("反序列化失败: 布阵阶段的对局不能读档");
    }

    return SavedGame{state, std::move(opponent), core::RngState{seed, rolls}};
}

}  // namespace

// 缺表时建表，已有表的结构留到首次存取时再检查，便于界面单独报告存档错误。
SaveManager::SaveManager(std::string_view db_path) : db_(std::string(db_path)) {
    Statement stmt(db_,
                   "CREATE TABLE IF NOT EXISTS saves (name TEXT PRIMARY KEY, data TEXT NOT NULL, "
                   "timestamp DATETIME DEFAULT CURRENT_TIMESTAMP);");
    stmt.step();
}

void SaveManager::ensure_schema() {
    if (schema_checked_) {
        return;
    }
    // 校验既有表的列布局：库可能不是本程序建的，或列定义与本程序不一致。
    {
        Statement info(db_, "PRAGMA table_info(saves);");
        bool has_name = false;
        bool has_data = false;
        bool has_timestamp = false;
        bool name_is_primary_key = false;
        int primary_key_columns = 0;
        while (info.step()) {
            const std::string column = info.column_text(1);
            has_name = has_name || column == "name";
            has_data = has_data || column == "data";
            has_timestamp = has_timestamp || column == "timestamp";
            // pk 是主键内的 1-based 序号，0 表示该列不属于主键。
            if (info.column_int(5) != 0) {
                ++primary_key_columns;
                name_is_primary_key = name_is_primary_key || column == "name";
            }
        }
        if (!has_name || !has_data || !has_timestamp) {
            throw std::runtime_error(
                "存档库结构不匹配: saves 表必须包含 name、data 与 timestamp 列");
        }
        // INSERT OR REPLACE 依赖 name 是唯一主键才能实现“同名覆盖”；没有主键或
        // 复合主键时，同名保存会静默插入重复行，必须在写数据前拒绝。
        if (!name_is_primary_key || primary_key_columns != 1) {
            throw std::runtime_error("存档库结构不匹配: saves 表的 name 必须是唯一主键列");
        }
    }

    // 结构版本：0 表示尚未写入（新建库），统一升级到当前版本；
    // 比当前版本新说明是被更新版本的程序写的，不猜语义，直接拒绝。
    {
        Statement version_query(db_, "PRAGMA user_version;");
        int version = 0;
        if (version_query.step()) {
            version = version_query.column_int(0);
        }
        if (version > kSchemaVersion) {
            throw std::runtime_error("存档库结构版本过新: " + std::to_string(version) +
                                     "，本程序支持到 " + std::to_string(kSchemaVersion));
        }
        if (version != kSchemaVersion) {
            Statement upgrade(db_, "PRAGMA user_version = " + std::to_string(kSchemaVersion) + ";");
            upgrade.step();
        }
    }
    schema_checked_ = true;
}

void SaveManager::save_game(const std::string& slot_name, const core::GameState& state,
                            const ai::Opponent& opponent, core::RngState rng) {
    ensure_schema();
    if (slot_name.empty()) {
        throw std::invalid_argument("存档名不能为空");
    }
    if (slot_name.size() > kMaxSlotNameLength) {
        throw std::invalid_argument("存档名过长: 最多 " + std::to_string(kMaxSlotNameLength) +
                                    " 字节");
    }
    if (slot_name.find('\0') != std::string::npos) {
        throw std::invalid_argument("存档名不能包含空字符");
    }
    // INSERT OR REPLACE：主键冲突时先删旧行再插入新行，timestamp 也随之刷新。
    Statement stmt(db_, "INSERT OR REPLACE INTO saves (name, data) VALUES (?, ?);");
    stmt.bind(1, slot_name);
    stmt.bind(2, serialize(state, opponent, rng));
    stmt.step();
}

std::optional<SavedGame> SaveManager::load_game(const std::string& slot_name) {
    ensure_schema();
    // 与保存端同一套命名规则；非法名字直接拒绝，而不是拿去查库。
    if (slot_name.empty() || slot_name.size() > kMaxSlotNameLength ||
        slot_name.find('\0') != std::string::npos) {
        throw std::invalid_argument("非法的存档名");
    }
    // name 是主键，最多命中一行，step() 一次即可判断槽位是否存在。
    Statement stmt(db_, "SELECT data FROM saves WHERE name = ?;");
    stmt.bind(1, slot_name);
    if (stmt.step()) {
        return deserialize(stmt.column_text(0));
    }
    return std::nullopt;
}

std::vector<std::string> SaveManager::list_saves() {
    ensure_schema();
    // 按保存时间从新到旧。DATETIME 精度到秒；同一秒内用名称升序做稳定的
    // 次级排序键，避免 SQLite 扫描顺序让列表每次打开都不同。
    // 上限 1000 条：列表只用于选择，不承担"全量导出"，避免库被写脏后
    // 一次性把几十万条名字读进内存。
    constexpr int kMaxListedSaves = 1000;
    Statement stmt(db_, "SELECT name FROM saves ORDER BY timestamp DESC, name ASC LIMIT ?;");
    stmt.bind(1, kMaxListedSaves);
    std::vector<std::string> names;
    while (stmt.step()) {
        names.push_back(stmt.column_text(0));
    }
    return names;
}

}  // namespace storage
