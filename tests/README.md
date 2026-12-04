# 测试职责与回归台账

本文是 `tests/` 的入口说明：每个 CTest 用例负责哪个契约、拿什么当 oracle、保护
[`docs/HISTORY.md`](../docs/HISTORY.md) 的哪些锚点。新增或合并用例时先改这里，再改
`tests/CMakeLists.txt`。

## 运行

```sh
ctest --test-dir build --output-on-failure
ctest --test-dir build -L ai
ctest --test-dir build -L core
cmake -P tools/check_repo.cmake
```

GUI 用例统一使用 `QT_QPA_PLATFORM=offscreen`；当前没有只在本地运行的视觉标签，完整回归
应运行全部用例。

全部用例都是独立可执行程序，共用 `test_support.h` 的 `expect()`/`finish()`，不引入
Catch2 或 GTest。`game_fixture.h` 提供局面构造与比较，用例按需使用；`test_support.h`/
`game_fixture.h` 不依赖 Qt，Qt 辅助放在 `qt_wait.h`。

规则 oracle 在 `reference_rules.h`/`.cpp`，只被 `test_core_rules` 链接。它不 include
`core/rules.h`，选子、方向、边界与结算都按规则文档手写，避免生产实现与 oracle 一起变化。

## 职责表

| 测试 | 唯一职责 | oracle | HISTORY 锚点 | 处置 |
| --- | --- | --- | --- | --- |
| `board_geometry` | 棋盘边缘格、窗口缩放、点击坐标、越界点击 | 几何表 | [`#board-remainder-click`](../docs/HISTORY.md#board-remainder-click) | 保留 |
| `core_rules` | 合法着法、选子顺序、吃子、终局、结算 | `reference_rules.h/.cpp` 手写 oracle | 无直接锚点 | 保留 |
| `fnv1a` | 标准 FNV-1a 64 已知向量与流式调用 | 公开测试向量 | 无 | 保留 |
| `state_validation` | 状态字段组合合法性、非法快照拒绝 | 字段组合表 | [`#save-unchecked-state`](../docs/HISTORY.md#save-unchecked-state) | 保留 |
| `game_state_guard` | `Game`/`Board` 误用、阶段错乱、异常 | 调用序列表 | [`#core-invariant-gaps`](../docs/HISTORY.md#core-invariant-gaps) | 保留 |
| `game_seed` | 种子、掷骰计数、读档续局 | 固定种子序列 | [`#seed-not-affecting-dice`](../docs/HISTORY.md#seed-not-affecting-dice) | 保留 |
| `ai_search` | 各搜索档合法着法、战术、固定种子复现 | 战术局面 + 固定种子 | [`#win-rate-truncated`](../docs/HISTORY.md#win-rate-truncated) | 保留；后续按行为拆分 |
| `ai_level` | 档位元数据、token、预设、`PlayerConfig`、随机源复用 | `kLevelPresets` 表与 token 往返；固定种子 | 无直接锚点 | 保留；吸收 `ai_random` 的种子/布阵断言 |
| `ai_baseline` | 一手贪婪/防守：合法、确定、抓住胜机与威胁 | 手工摆出的两手局面 | 无直接锚点 | 保留；只给对手池用 |
| `ai_match` | 配对、播种、红蓝互换、非法组合、双方布阵与逐手耗时条数 | 局记录表 | 无直接锚点 | 保留 |
| `ntuple_train_depth` | 训练器 `--depth` 影响训练轨迹 | depth 1/2 权重 SHA-256 | [`#ntuple-train-depth-ignored`](../docs/HISTORY.md#ntuple-train-depth-ignored) | 保留 |
| `ntuple_train_validation` | 训练器帮助/非法浮点参数 | 退出码 + 输出不存在 | [`#ntuple-invalid-float`](../docs/HISTORY.md#ntuple-invalid-float) | 保留 |
| `botzone_protocol` | 请求/响应帧、布阵、非法帧、AI 着法 | JSON 金样本 | [`#botzone-invalid-piece`](../docs/HISTORY.md#botzone-invalid-piece)、[`#botzone-int-truncation`](../docs/HISTORY.md#botzone-int-truncation) | 保留 |
| `save_level` | 档位缺失/损坏/溢出 | token 金样本 | [`#save-level-overflow`](../docs/HISTORY.md#save-level-overflow)、[`#layout-save-unrecoverable`](../docs/HISTORY.md#layout-save-unrecoverable)、[`#save-level-unvalidated`](../docs/HISTORY.md#save-level-unvalidated) | 保留 |
| `storage_roundtrip` | 全字段序列化往返、存档列表 | 显式 token 表 | [`#save-unchecked-state`](../docs/HISTORY.md#save-unchecked-state)、[`#layout-save-unrecoverable`](../docs/HISTORY.md#layout-save-unrecoverable) | 保留 |
| `storage_bind` | SQLite 绑定失败不被忽略 | 失败注入 | [`#storage-bind-ignored`](../docs/HISTORY.md#storage-bind-ignored) | 保留 |
| `gui_reconcile` | AI 回合续跑、异常中止、定时器取消 | 阶段状态机 | [`#gui-load-stuck`](../docs/HISTORY.md#gui-load-stuck)、[`#gui-ai-error-stuck`](../docs/HISTORY.md#gui-ai-error-stuck)、[`#gui-stale-timer`](../docs/HISTORY.md#gui-stale-timer) | 保留 |
| `gui_status` | 状态栏文案、掷骰失败按钮恢复 | 用户可见文案与可用性 | [`#gui-status-empty-dice`](../docs/HISTORY.md#gui-status-empty-dice)、[`#gui-roll-button-stuck`](../docs/HISTORY.md#gui-roll-button-stuck) | 保留 |
| `gui_game_widget` | 点击走子、吃子、进角获胜、历史 | 用户可见状态 | 无直接锚点 | 保留 |
| `toast_fade` | 提示显示/隐藏、重复提示 | 可见性 | [`#gui-toast-fade`](../docs/HISTORY.md#gui-toast-fade) | 保留 |
| `dice_widget` | 合法/非法点数的绘制结果 | 有/无错误标记 | 无 | 保留；唯一无锚点的 GUI 视觉用例 |
| `gui_dialogs` | 布阵/存档/暂停对话框 | 控件状态 | [`#gui-dialog-outside-try`](../docs/HISTORY.md#gui-dialog-outside-try) | 保留 |
| `gui_start_guard` | 开局异常边界：标准异常/未知异常不穿出回调 | 注入抛异常动作 | [`#gui-new-game-exception`](../docs/HISTORY.md#gui-new-game-exception) | 保留（补缺口） |
| `gui_style` | QSS 字体点字号、下拉弹层警告 | 字体属性 + 警告捕获 | [`#gui-combo-font-warning`](../docs/HISTORY.md#gui-combo-font-warning) | 保留 |
| `cli_lifecycle` | 启动后 EOF、主菜单主动退出、`--db` | 退出码、EOF/告别文案与数据库落盘 | [`#cli-eof-loop`](../docs/HISTORY.md#cli-eof-loop) | 保留（合并原 `cli_eof` 与 `cli_exit`） |
| `cli_session` | 主菜单到开局、错误输入重试、中途 EOF | 交互脚本 | [`#cli-empty-dice`](../docs/HISTORY.md#cli-empty-dice) | 保留 |
| `cli_args` | 未知参数、缺值、退出码 2 | 参数表 | 无 | 保留 |
| `cli_flow` | 存档、退出、读档 | 数据库状态 | 无直接锚点 | 保留 |
| `cli_broken_db` | saves 表损坏、读档失败 | 损坏库 fixture | [`#cli-db-open-crash`](../docs/HISTORY.md#cli-db-open-crash) | 保留 |
| `cli_endgame` | 人类一手获胜后的终局展示 | 固定终局存档 | 无 | 保留 |
| `cli_eof_after_ai` | 电脑一手终结后 stdin 结束仍展示终局 | 固定 AI 终局存档 + EOF | [`#cli-eof-after-ai`](../docs/HISTORY.md#cli-eof-after-ai) | 保留（补缺口） |
| `match_cli` | 匹配工具参数表、布阵来源、镜像自检、CSV 报告往返 | 退出码 + 输出关键字 + CSV 结构 | 无 | 新增 |
| `parse_integer` | `parse` 模块的纯解析边界、整行数字 | 输入/输出表 | 无 | 保留 |
| `menu_input` | 菜单编号 1..N 的范围校验 | 输入/输出表 | 无 | 新增 |
| `parse_args` | `parse::Args` 的两种写法、缺值、未知与位置参数 | 输入/输出表 | 无 | 新增 |

## 已确认的缺口

- 无已知未覆盖的 HISTORY 锚点。`#gui-new-game-exception` 的开局异常边界由
  `gui_start_guard` 注入异常覆盖；模态对话框与实际落盘失败不在自动化范围内。
- `#cli-eof-after-ai` 已由 `cli_eof_after_ai` 覆盖。

## 维护规则

- 一个用例只负责一个契约；同一契约的表驱动分支留在同一用例内。
- oracle 不调用生产实现生成期望值。规则用独立手写实现，存储用显式 token，AI 用战术局面和固定种子。
- 有 HISTORY 锚点的用例不能直接删；合并时锚点断言必须一并转移。
- 删除只在“无锚点、无唯一职责、覆盖已由新用例接管”同时成立时进行。
- 新增档位、串行化字段或 GUI 流程时，先更新职责表，再改测试。
