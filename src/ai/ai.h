/// @file src/ai/ai.h
/// @brief 布阵与走子决策接口，按档位选择不同的决策实现。
///
/// 各档位共用同一套布阵，走子策略由 `kLevelPresets` 指定。
/// 决策只读传入的局面，合法着法与胜负判定复用 core。
/// 决策线程各自维护随机种子和 n-tuple 权重缓存。

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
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

/// @brief 存档记录预设的枚举值。新值追加在末尾，菜单顺序由 `kLevelPresets` 决定。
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
/// @note token 必须唯一且非空；`kAllLevels` 由这张表派生，避免两份档位列表漂移。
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

/// @brief 默认布阵：己方第 i 个初始格放 `layout[i]` 号棋子。
/// @note `{1,2,5,6,3,4}` 与 `{6,5,2,1,4,3}` 在规则下完全等价：把棋子号码映射为 7-k、
///       同时把骰面映射为 7-d，"骰到几走几、死了找左右邻居"的选子规则逐条对应，
///       因此两者是同一个布阵的两种写法。
inline constexpr core::Board::Layout kDefaultLayout{1, 2, 5, 6, 3, 4};

/// @brief 未显式指定档位时使用的 AI。
/// @note 更换默认档前按 docs/DESIGN.md 的约定进行配对比赛。
inline constexpr Level kDefaultLevel = Level::Search;

/// @brief 全部预设编号，供校验存档和遍历测试使用。
/// @note 长度由预设表推导，新增档位不需要再维护第二份列表。
inline const auto kAllLevels = [] {
    std::array<Level, kLevelPresets.size()> levels{};
    for (std::size_t i = 0; i < kLevelPresets.size(); ++i) {
        levels[i] = kLevelPresets[i].level;
    }
    return levels;
}();

/// @brief 判断枚举值是否是已定义的 AI 档位。
/// @param level 待检查的档位
/// @return 属于 kAllLevels 时返回 true；越界的枚举值返回 false
/// @note 存档与协议边界用它拒绝 `static_cast<Level>(99)` 这类值，
///       避免把非法档位写进数据库或交给 `decide_move()`。
[[nodiscard]] inline bool is_valid_level(Level level) noexcept {
    for (const Level candidate : kAllLevels) {
        if (candidate == level) {
            return true;
        }
    }
    return false;
}

/// @brief AI 档位的展示名，供 CLI / GUI 输出或日志使用。
/// @param level 待取名的档位
/// @return `kLevelPresets` 中的中文名称；传入越界的枚举值时返回"未知"
[[nodiscard]] std::string level_name(Level level);

/// @brief AI 档位的命令行/CSV 标记。
/// @param level 待取标记的档位
/// @return `kLevelPresets` 中的小写 ASCII 标记；传入越界的枚举值时返回空串
[[nodiscard]] std::string_view level_token(Level level);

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

/// @brief 查找档位预设。
/// @param level 档位
/// @return 指向静态预设的指针；越界枚举值返回 `nullptr`
[[nodiscard]] const PlayerConfig* level_preset(Level level) noexcept;

/// 返回该方的布阵方案，即 `kDefaultLayout`。
/// 返回值语义与 core::Board::setup_custom 的 layout 参数一致：
/// 下标 i 对应己方第 i 个初始格（红方自左上、蓝方自右下按固定顺序排列）。
/// @note 各档位共用同一套布阵，因此本接口不接受 `Level`；档位差异只体现在走子决策上。
/// @note 红蓝两侧使用同一个数组即可：棋盘与初始区在 180° 旋转下互换，
///       所以"红方用 L"与"蓝方用 L"是同一局面的旋转像。
/// @note 布阵与种子无关；种子只影响走子决策。
[[nodiscard]] core::Board::Layout decide_layout();

/// @brief 提前加载并校验四子表，后续搜索共用这份只读数据。
/// @throws std::runtime_error 无法读取文件或校验失败。
void preload_endgame_table();

/// @brief 显式设置随机种子，便于测试/复现。
/// 在执行决策的线程调用。走子时用种子和局面构造随机引擎，限时搜索仍受负载影响。
void set_random_seed(unsigned int seed);

/// @brief 估算当前行棋方的胜率，范围 [0, 1]。
/// 通过单方竞速分布表合成，不设"材料价值"项；终局直接返回 0/1。
/// @note 仅用于诊断和测试，始终返回竞速评估，不随玩家的评估配置变化。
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
/// @param config 组合配置；`Random` 只能与 `Race` 组合
/// @param cache 可选的对局缓存。留空时每次决策独立，重放固定节点预算时应留空。
/// @param cancelled 本次请求的取消标志，可留空。调用方须保持它有效至决策结束。
/// @return 一步合法走法
/// @throws SearchCancelled 检测到调用方取消
/// @throws std::invalid_argument 组合非法、阶段不对或没有合法着法
/// @throws std::runtime_error 所需的四子表或 n-tuple 权重缺失、格式不符或校验失败
/// @note 这是唯一的组合入口；`decide_move(Level)` 只是查预设后转调本函数。
[[nodiscard]] core::Move decide_move(const core::GameState& state, const PlayerConfig& config,
                                     SearchCache* cache = nullptr,
                                     const std::atomic_bool* cancelled = nullptr);

/// @brief 为当前回合方选择一步走法。
/// @param state 当前对局状态，只读
/// @param level AI 档位，默认 `kDefaultLevel`
/// @param cancelled 本次请求的取消标志，生命周期与组合接口相同
/// @return 一步合法走法；具体策略由 level 决定
/// @throws SearchCancelled 检测到调用方取消
/// @throws std::invalid_argument phase 不是 `Thinking`，
///         或 level 不是已定义的档位
/// @throws std::invalid_argument 枚举不到任何合法着法（局面不自洽）
[[nodiscard]] core::Move decide_move(const core::GameState& state, Level level = kDefaultLevel,
                                     const std::atomic_bool* cancelled = nullptr);

}  // namespace ai
