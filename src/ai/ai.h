/// @file src/ai/ai.h
/// @brief 布阵、电脑预设与走子决策接口。
/// @note 决策只读局面。每个决策线程独立维护随机种子和 n-tuple 权重缓存。

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "config.h"
#include "core/game_state.h"
#include "core/types.h"

namespace ai {

namespace detail {
class TranspositionTable;
}

/// @brief 调用方撤销了本次决策，搜索不再返回走法。正常用完预算时仍会选步。
class SearchCancelled final : public std::exception {
public:
    const char* what() const noexcept override {
        return "搜索已取消";
    }
};

/// @brief 预设标识。菜单顺序由 `kLevelPresets` 决定，选定后只保留配置。
enum class Level : std::uint8_t {
    Random,  ///< 在合法走法中均匀随机选择。
    Search,  ///< 固定深度的 Expectiminimax（期望搜索）+ 竞速胜率评估。
    Mcts,    ///< 蒙特卡洛树搜索，用竞速表安排走法的尝试顺序。
    Graph,   ///< 有界可达状态图上的反向归纳 + 竞速边界估值。
    Greedy,  ///< 只比较走完一步后的局面。
};

/// @brief GUI、CLI 和配对赛共用的预设。玩家按下棋方式选对手，算法名由配置给出。
struct LevelPreset {
    Level level;
    std::string_view token;  ///< 配对赛的小写 ASCII 标记
    std::string_view name;   ///< 玩家看到的对手名称
    std::string_view hint;   ///< 选对手时展示的走棋特点
    PlayerConfig config;

    /// @brief 用算法名和一句话说明这个对手怎么下棋。
    [[nodiscard]] std::string description() const;
};

/// @brief 档位预设表；新增档位只改这里与 `Level` 的枚举定义。
/// @note 各预设的标识和非空 token 必须唯一。
/// @note 菜单顺序不表示棋力。为缩短玩家等待时间，部分档位使用低于 `config.h` 默认值的预算。
inline const auto kLevelPresets = [] {
    PlayerConfig graph{SearchKind::Graph};
    graph.graph.max_nodes = 20000;
    PlayerConfig mcts{SearchKind::Mcts};
    mcts.mcts.playouts = 1500;
    return std::array{
        LevelPreset{Level::Search, "search", "常规对弈", "提前想几步，考虑骰点和你的回应。",
                    PlayerConfig{SearchKind::Expectiminimax}},
        LevelPreset{Level::Graph, "graph", "逐层推演", "先看一遍所有走法，再逐层往后算。", graph},
        LevelPreset{Level::Mcts, "mcts", "模拟对局", "反复模拟，重点研究有希望的走法。", mcts},
        LevelPreset{Level::Random, "random", "随机陪练", "随机挑一种走法，适合熟悉规则。",
                    PlayerConfig{SearchKind::Random}},
        LevelPreset{Level::Greedy, "greedy", "只看一步", "挑眼前最有利的一步，不考虑你怎么回。",
                    PlayerConfig{SearchKind::Greedy}},
    };
}();

/// @brief Botzone 使用四子表，期望搜索按时间预算逐层加深。
/// @note 预算只约束搜索，还要给收发消息和机器负载波动留出时间。
inline const auto kBotzoneConfig = [] {
    PlayerConfig config{SearchKind::Expectiminimax};
    config.expectiminimax.max_depth = 0;
    config.expectiminimax.min_depth = 4;
    config.expectiminimax.time_budget_ms = 800;
    config.use_endgame_table = true;
    return config;
}();

/// @brief 电脑各档位共用的固定布阵，按己方初始格的顺序排列棋子编号。
/// @note 棋子编号与骰点同时按 7 − n 反转，选子规则仍一一对应，较小和较大的方向互换。
inline constexpr core::Board::Layout kDefaultLayout{1, 2, 5, 6, 3, 4};

/// @brief 命令行、图形界面和配对赛的默认预设。
/// @note 更换默认档前按 docs/DESIGN.md 的约定进行配对比赛。
inline constexpr Level kDefaultLevel = Level::Search;

/// @brief 把命令行/CSV 标记解析成档位，大小写不敏感。
/// @param token 待解析的标记，例如 `random`、`search`、`mcts`
/// @return 匹配的档位；空串或未知标记返回 `std::nullopt`
[[nodiscard]] std::optional<Level> parse_level_token(std::string_view token);

/// @brief 搜索算法的小写 ASCII 标记。
/// @param search 搜索算法
/// @return 已登记的搜索标记，越界值返回空串
[[nodiscard]] std::string_view search_token(SearchKind search);

/// @brief 评估函数的小写 ASCII 标记。
/// @param eval 评估函数
/// @return `race`、`ntuple` 之一；越界值返回空串
[[nodiscard]] std::string_view eval_token(EvalKind eval);

/// @brief 把标记解析成搜索算法，大小写不敏感。
/// @param token 待解析的标记
/// @return 匹配的搜索算法；空串或未知标记返回 `std::nullopt`
[[nodiscard]] std::optional<SearchKind> parse_search_token(std::string_view token);

/// @brief 把标记解析成评估函数，大小写不敏感。
/// @param token 待解析的标记
/// @return 匹配的评估函数；空串或未知标记返回 `std::nullopt`
[[nodiscard]] std::optional<EvalKind> parse_eval_token(std::string_view token);

/// @brief 组合配置的展示名，例如“期望搜索 + n-tuple”。
/// @param config 已通过 `is_valid_player_config()` 校验的组合
/// @return 搜索名 +（评估为 n-tuple 时的）“ + n-tuple”
[[nodiscard]] std::string player_name(const PlayerConfig& config);

/// @brief 取出预设配置。需要调整参数时复制一份再改。
/// @throws std::invalid_argument 没有对应的预设。
[[nodiscard]] const PlayerConfig& level_preset(Level level = kDefaultLevel);

/// @brief 所有电脑对手均返回 kDefaultLayout，布阵与随机种子无关。
/// @note 两方初始格互为 180° 旋转，红蓝使用同一排列即可。
[[nodiscard]] core::Board::Layout decide_layout();

/// @brief 提前加载并校验四子表，后续搜索共用这份只读数据。
/// @throws std::runtime_error 无法读取文件或校验失败。
void preload_endgame_table();

/// @brief 设置当前线程的 AI 随机种子。种子、棋盘、行棋方和骰点相同时，抽签序列相同。
/// @note 在执行决策的线程调用。限时和跨手缓存可能改变实际完成的搜索。
void set_random_seed(std::uint32_t seed);

/// @brief 用竞速表估算当前行棋方的胜率，仅供诊断与测试。
/// @return 结果在 [0, 1] 内。未指定行棋方时返回 0，否则终局按该方胜负返回 1 或 0。
[[nodiscard]] double estimate_win_rate(const core::GameState& state);

/// @brief 同一局内连续决策共用的搜索缓存。新开一局或重放完整历史前调用 clear()。
/// @note 仅期望搜索搭配竞速评估时跨手复用结果。缓存由调用方持有，不随局面存档。
class SearchCache {
public:
    SearchCache();
    ~SearchCache();

    /// @brief 清除上一局的结果，保留已分配的空间。
    void clear() noexcept;

private:
    std::unique_ptr<detail::TranspositionTable> table_;
    friend core::Move decide_move(const core::GameState&, const PlayerConfig&, SearchCache*,
                                  const std::atomic_bool*);
};

/// @brief 按搜索/评估组合选择一步走法。
/// @param state 当前对局状态，只读
/// @param config 通过 is_valid_player_config() 校验的算法与评估配置。
/// @param cache 可选的对局缓存，搜索可能写入或清空它。独立复跑固定节点预算时应留空。
/// @param cancelled 本次请求的取消标志，可留空。调用方须保持它有效至决策结束。
/// @return 一步合法走法
/// @throws SearchCancelled 检测到调用方取消
/// @throws std::invalid_argument 局面或配置非法、阶段不对或没有合法着法。
/// @throws std::runtime_error 所需的四子表或 n-tuple 权重缺失、格式不符或校验失败
[[nodiscard]] core::Move decide_move(const core::GameState& state, const PlayerConfig& config,
                                     SearchCache* cache = nullptr,
                                     const std::atomic_bool* cancelled = nullptr);

}  // namespace ai
