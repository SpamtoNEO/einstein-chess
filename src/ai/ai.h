/// @file src/ai/ai.h
/// @brief 布阵与走子决策接口，按档位选择不同的决策实现。
///
/// 各档位共用同一套布阵策略与随机源，只在走子决策上不同：
/// - `Level::Random` 在全部合法着法中均匀随机，适合最低难度或作为对照基线；
/// - `Level::Search` 是固定深度的 Expectiminimax：己方/对方为 MAX/MIN 节点，
///   掷骰为 CHANCE 节点（1..kDiceFaceCount 等概率），叶节点用竞速分布表估算胜率；
/// - `Level::Mcts` 是带机会节点的蒙特卡洛树搜索：走子节点按 PUCT 选择，
///   掷骰节点按 1..kDiceFaceCount 等概率采样，叶节点用竞速表与固定深度 Expectiminimax 估值；
/// - `Level::Graph` 在有界可达状态图上做反向归纳，边界用竞速表或 n-tuple 估值。
/// 评估函数不是用户档位：n-tuple 作为 `EvalKind::Ntuple` 配置，与搜索算法组合使用。
///
/// 规则、合法着法枚举与结算全部复用 core，AI 不维护第二套规则。
///
/// 线程约定：模块只保存一个种子，抽签引擎在每次决策时按“种子 + 局面”现构造，
/// 因此同一局面在同一种子下总是给出同一结果，读档不需要额外保存 AI 的状态；
/// 决策函数不修改传入局面，可与其它只读调用并发执行。

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "config.h"
#include "core/game_state.h"
#include "core/types.h"

namespace ai {

/// @brief AI 档位预设；每个档位是一套搜索算法与评估函数的具名组合。
/// @note 新增档位时：追加枚举值，并在 `kLevelPresets` 中登记 token、展示名与组合。
///       搜索/评估分发由 `PlayerConfig` 统一完成，档位本身不写第二套 switch。
///       `kDefaultLevel` 取当前匹配赛实测最强的一档；新档位要验证后再决定是否切换。
/// 数值按声明顺序写入存档；只追加，不重排或删除已有值。
enum class Level : std::uint8_t {
    Random,  ///< 布阵与走子都均匀随机，只保证决策合法。
    Search,  ///< 固定深度的 Expectiminimax（期望搜索）+ 竞速胜率评估。
    Mcts,    ///< 带机会节点的蒙特卡洛树搜索 + 竞速先验。
    Graph,   ///< 有界可达状态图上的反向归纳 + 竞速边界估值。
};

/// @brief 一个档位预设：枚举值、命令行/CSV 标记、展示名与对应的组合配置。
struct LevelPreset {
    Level level;             ///< 枚举值
    std::string_view token;  ///< 供 CLI、CSV 与测试使用的小写 ASCII 标记
    std::string_view name;   ///< 供界面、日志与文档引用的中文展示名
    PlayerConfig config;     ///< 该预设对应的搜索/评估组合
};

/// @brief 档位预设表；新增档位只改这里与 `Level` 的枚举定义。
/// @note token 必须唯一且非空；`kAllLevels` 由这张表派生，避免两份档位列表漂移。
/// @note 这里的顺序是界面菜单与算法谱系顺序，不表示实测强度；Graph 与 Mcts
///       对 Search 的胜率在统计误差内接近，二者顺序不代表强弱。
/// @note 预算分两套口径：`config.h` 里的字段默认值是**基准口径**（匹配赛矩阵与
///       `docs/EXPERIMENTS.md` 的已发布数字都按它测），不是最优预算；下面是**可玩口径**，
///       以参考机上每手 p95 不超过 100 ms 为目标（Graph 20000 节点约 62 ms、
///       Mcts 1500 模拟约 79 ms、Search 固定深度 5 约 62 ms）。基准口径刻意不跟随
///       可玩口径：改了它，历史数字就失去可比性。
inline constexpr std::array kLevelPresets = {
    LevelPreset{Level::Search, "search", "期望搜索",
                PlayerConfig{SearchKind::Expectiminimax, EvalKind::Race, {}, {}, {}, {}}},
    LevelPreset{Level::Graph, "graph", "有界图搜索",
                PlayerConfig{SearchKind::Graph, EvalKind::Race, {}, {}, {}, GraphConfig{20000}}},
    LevelPreset{Level::Mcts, "mcts", "蒙特卡洛树搜索",
                PlayerConfig{SearchKind::Mcts, EvalKind::Race, {}, MctsConfig{1500}, {}}},
    LevelPreset{Level::Random, "random", "随机",
                PlayerConfig{SearchKind::Random, EvalKind::Race, {}, {}, {}}},
};

/// @brief Botzone 等无人值守调用使用的强默认配置。
/// @note 预算按墙钟给：平台每秒一手，宁可少搜一层也不能判超时。节点预算保持 0（不限），
///       迭代加深会一直加深到 `max_depth` 8 或者墙钟耗尽为止，机器快就多搜、机器慢就少搜。
///       800 ms 是给进程启动、读入与写出留的余量：实测裁判机把每回合记成"搜索时间 +
///       约 100 ms 固定开销"，850 ms 预算下最慢一手已到 969 ms，只剩 31 ms 余量；降到
///       800 ms 后四个标准局面的到达深度与 850 ms 相同，余量回到约 100 ms。
/// @note 墙钟预算只在这里启用：界面档位、测试与匹配工具一律保持 0，因此产品侧仍然
///       逐位可复现；只有 Botzone 这一路不承诺同一局面给同一着法（见 `docs/BOTZONE.md`）。
/// @note `max_depth` 8 是保险：残局若已到 d8，再深既无收益又会放大置换表内存。
/// @note 早先用节点预算标定（500k→300k），每改一次计数口径都要重标定；墙钟预算把这件事
///       变成"留够余量即可"，代价是放弃可复现。
inline constexpr PlayerConfig kBotzoneConfig{SearchKind::Expectiminimax,
                                             EvalKind::Race,
                                             SearchConfig{8, 4, 0, 800},
                                             MctsConfig{},
                                             {},
                                             GraphConfig{}};

/// @brief 默认布阵：己方第 i 个初始格放 `layout[i]` 号棋子。
/// @note `{1,2,5,6,3,4}` 与 `{6,5,2,1,4,3}` 在规则下完全等价：把棋子号码映射为 7-k、
///       同时把骰面映射为 7-d，"骰到几走几、死了找左右邻居"的选子规则逐条对应，
///       因此两者是同一个布阵的两种写法。满强度实测对顺序布阵分别为 53.20% 与 54.00%，
///       差异在 1000 局的噪声内。
/// @note 同一排列同时出现在 HaGemiNeon（固定）与 TmzEinSearch（离线训练后概率最高）的布阵里，
///       三者互不通气却收敛到同一片区域。
inline constexpr std::array<int, core::Board::kChessCount> kDefaultLayout{1, 2, 5, 6, 3, 4};

/// @brief 未显式指定档位时使用的 AI。
/// @note 默认档取当前匹配赛最强的一档；切换需附 200 局以上配对结果，不能按算法新旧决定。
inline constexpr Level kDefaultLevel = Level::Search;

/// @brief 全部可选档位，由 `kLevelPresets` 派生，供界面生成下拉框与命令行菜单。
/// @note 长度由预设表推导，新增档位不需要再维护第二份列表。
inline constexpr auto kAllLevels = [] {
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
[[nodiscard]] constexpr bool is_valid_level(Level level) noexcept {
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
/// @return `random`、`search`、`mcts`、`graph` 之一；越界值返回空串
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
[[nodiscard]] std::array<int, core::Board::kChessCount> decide_layout();

/// @brief 显式设置随机种子，便于测试/复现。
/// 种子对整个进程生效；走子决策按“种子 + 局面”现构造引擎，因此同一种子下
/// 同一局面总是给出同一决策，读档后的续玩与存档前一致。
void set_random_seed(unsigned int seed);

/// @brief 估算当前行棋方的胜率，范围 [0, 1]。
/// 通过单方竞速分布表合成，不设"材料价值"项；终局直接返回 0/1。
/// @note 这是 Search、Mcts 与 n-tuple 配置共用的竞速评估接口；随机档没有局面评估模型，
///       因此本接口不接受 `Level`，始终按竞速表的口径计算。
/// @note 供诊断与测试使用；decide_move 的叶节点评估与此一致。
[[nodiscard]] double estimate_win_rate(const core::GameState& state);

/// @brief 按搜索/评估组合选择一步走法。
/// @param state 当前对局状态，只读
/// @param config 组合配置；`Random` 只能与 `Race` 组合
/// @return 一步合法走法
/// @throws std::invalid_argument 组合非法、阶段不对或没有合法着法
/// @throws std::runtime_error 需要 n-tuple 但权重文件缺失、格式不符或校验失败
/// @note 这是唯一的组合入口；`decide_move(Level)` 只是查预设后转调本函数。
[[nodiscard]] core::Move decide_move(const core::GameState& state, const PlayerConfig& config);

/// @brief 为当前回合方选择一步走法。
/// @param state 当前对局状态，只读
/// @param level AI 档位，默认 `kDefaultLevel`（当前为 `Search`）
/// @return 一步合法走法；具体策略由 level 决定
/// @throws std::invalid_argument phase 不是 `Player1Thinking` / `Player2Thinking`，
///         或 level 不是已定义的档位
/// @throws std::invalid_argument 枚举不到任何合法着法（局面不自洽）
[[nodiscard]] core::Move decide_move(const core::GameState& state, Level level = kDefaultLevel);

}  // namespace ai
