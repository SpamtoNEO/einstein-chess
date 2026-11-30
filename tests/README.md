# 测试职责与回归台账

本文是 `tests/` 的入口说明：每个 CTest 用例负责哪个契约、拿什么当 oracle、保护
[`docs/HISTORY.md`](../docs/HISTORY.md) 的哪些锚点。新增或合并用例时先改这里，再改
`tests/CMakeLists.txt`。

## 运行

```sh
ctest --test-dir build --output-on-failure
ctest --test-dir build -L ai
ctest --test-dir build -LE gui-visual
cmake -P tools/check_repo.cmake
```

GUI 用例统一使用 `QT_QPA_PLATFORM=offscreen`。视觉型 GUI 用例带 `gui-visual` 标签，日常
快速回归可以跳过；完整回归仍应运行全部用例。

全部用例都是独立可执行程序，共用 `test_support.h` 的 `expect()`/`finish()`，不引入
Catch2 或 GTest。`game_fixture.h` 提供局面构造与比较，用例按需使用；`test_support.h`/
`game_fixture.h` 不依赖 Qt，Qt 辅助放在 `qt_wait.h`。

规则 oracle 在 `reference_rules.h`/`.cpp`，只被 `test_core_rules` 链接。它不 include
`core/rules.h`，选子、方向、边界与结算都按规则文档手写，避免生产实现与 oracle 一起变化。

## 职责表

| 测试 | 唯一职责 | oracle | HISTORY 锚点 | 处置 |
| --- | --- | --- | --- | --- |
| `board_geometry` | 棋盘边缘格、窗口缩放、点击坐标、越界点击 | 几何表 | [`#board-remainder-click`](../docs/HISTORY.md#board-remainder-click) | 保留 |
| `ai_random` | 随机档种子复现、异种子变化、布阵排列 | 固定种子 | [`#ai-shared-rng`](../docs/HISTORY.md#ai-shared-rng)、[`#seed-not-affecting-dice`](../docs/HISTORY.md#seed-not-affecting-dice) | 后续并入 `ai_level` |
| `core_rules` | 合法着法、选子顺序、吃子、终局、结算 | `reference_rules.h/.cpp` 手写 oracle | 无直接锚点 | 保留 |
| `state_validation` | 状态字段组合合法性、非法快照拒绝 | 字段组合表 | [`#save-unchecked-state`](../docs/HISTORY.md#save-unchecked-state) | 保留 |
| `game_state_guard` | `Game`/`Board` 误用、阶段错乱、异常 | 调用序列表 | [`#core-invariant-gaps`](../docs/HISTORY.md#core-invariant-gaps) | 保留 |
| `game_seed` | 种子、掷骰计数、读档续局 | 固定种子序列 | [`#seed-not-affecting-dice`](../docs/HISTORY.md#seed-not-affecting-dice) | 保留 |
| `ai_search` | 各搜索档合法着法、战术、固定种子复现 | 战术局面 + 固定种子 | [`#win-rate-truncated`](../docs/HISTORY.md#win-rate-truncated) | 保留；后续按行为拆分 |
| `ai_level` | 档位元数据、token、预设、`PlayerConfig` | `kLevelPresets` 表与 token 往返 | 无直接锚点 | 保留；吸收 `ai_random` |
| `ai_match` | 配对、播种、红蓝互换、非法组合 | 局记录表 | 无直接锚点 | 保留 |
| `ntuple_train_depth` | 训练器 `--depth` 影响训练轨迹 | depth 1/2 权重 SHA-256 | [`#ntuple-train-depth-ignored`](../docs/HISTORY.md#ntuple-train-depth-ignored) | 保留 |
| `botzone_protocol` | 请求/响应帧、布局、非法帧、AI 着法 | JSON 金样本 | [`#botzone-invalid-piece`](../docs/HISTORY.md#botzone-invalid-piece)、[`#botzone-int-truncation`](../docs/HISTORY.md#botzone-int-truncation) | 保留 |
| `save_level` | 档位缺失/损坏/溢出 | token 金样本 | [`#save-level-overflow`](../docs/HISTORY.md#save-level-overflow)、[`#layout-save-unrecoverable`](../docs/HISTORY.md#layout-save-unrecoverable)、[`#save-level-unvalidated`](../docs/HISTORY.md#save-level-unvalidated) | 保留 |
| `storage_roundtrip` | 全字段序列化往返、存档列表 | 显式 token 表 | [`#save-unchecked-state`](../docs/HISTORY.md#save-unchecked-state)、[`#layout-save-unrecoverable`](../docs/HISTORY.md#layout-save-unrecoverable) | 保留 |
| `storage_bind` | SQLite 绑定失败不被忽略 | 失败注入 | [`#storage-bind-ignored`](../docs/HISTORY.md#storage-bind-ignored) | 保留 |
| `gui_reconcile` | AI 回合续跑、异常中止、定时器取消 | 阶段状态机 | [`#gui-load-stuck`](../docs/HISTORY.md#gui-load-stuck)、[`#gui-ai-error-stuck`](../docs/HISTORY.md#gui-ai-error-stuck)、[`#gui-stale-timer`](../docs/HISTORY.md#gui-stale-timer) | 保留 |
| `gui_status` | 状态栏文案、掷骰失败按钮恢复 | 用户可见文案与可用性 | [`#gui-status-empty-dice`](../docs/HISTORY.md#gui-status-empty-dice)、[`#gui-roll-button-stuck`](../docs/HISTORY.md#gui-roll-button-stuck) | 保留 |
| `gui_game_widget` | 点击走子、吃子、进角获胜、历史 | 用户可见状态 | 无直接锚点 | 保留 |
| `toast_fade` | 提示显示/隐藏、重复提示 | 可见性 | [`#gui-toast-fade`](../docs/HISTORY.md#gui-toast-fade) | 保留 |
| `dice_widget` | 合法/非法点数的绘制结果 | 有/无错误标记 | 无 | 保留；唯一无锚点的 GUI 视觉用例 |
| `gui_dialogs` | 布阵/存档/暂停对话框、异常边界 | 控件状态 | [`#gui-dialog-outside-try`](../docs/HISTORY.md#gui-dialog-outside-try) | 保留；补 `#gui-new-game-exception` |
| `gui_style` | QSS 字体点字号、下拉弹层警告 | 字体属性 + 警告捕获 | [`#gui-combo-font-warning`](../docs/HISTORY.md#gui-combo-font-warning) | 保留 |
| `cli_eof` | 启动后 stdin 立即 EOF | 退出码与 EOF 文案 | [`#cli-eof-loop`](../docs/HISTORY.md#cli-eof-loop) | 后续并入 `cli_lifecycle` |
| `cli_exit` | 主菜单主动退出、`--db` | 退出码与告别文案 | 无 | 后续并入 `cli_lifecycle` |
| `cli_session` | 主菜单到开局、错误输入重试、中途 EOF | 交互脚本 | [`#cli-empty-dice`](../docs/HISTORY.md#cli-empty-dice) | 保留 |
| `cli_args` | 未知参数、缺值、退出码 2 | 参数表 | 无 | 保留 |
| `cli_flow` | 存档、退出、读档 | 数据库状态 | 无直接锚点 | 保留 |
| `cli_broken_db` | saves 表损坏、读档失败 | 损坏库 fixture | [`#cli-db-open-crash`](../docs/HISTORY.md#cli-db-open-crash) | 保留 |
| `cli_endgame` | 终局存档与终局展示 | 固定终局存档 | 无 | 保留；补 `#cli-eof-after-ai` |
| `cli_input` | 纯解析边界、整行数字 | 输入/输出表 | 无 | 保留 |

## 已确认的缺口

- [`#gui-new-game-exception`](../docs/HISTORY.md#gui-new-game-exception)：开局异常穿出菜单回调。
  当前没有稳定自动化入口，优先在 `gui_dialogs` 加可控异常注入。
- [`#cli-eof-after-ai`](../docs/HISTORY.md#cli-eof-after-ai)：AI 一手终结对局后 stdin 结束。
  在 `cli_endgame` 追加 EOF 输入，不新增测试进程。

## 维护规则

- 一个用例只负责一个契约；同一契约的表驱动分支留在同一用例内。
- oracle 不调用生产实现生成期望值。规则用独立手写实现，存储用显式 token，AI 用战术局面和固定种子。
- 有 HISTORY 锚点的用例不能直接删；合并时锚点断言必须一起迁移。
- 删除只在“无锚点、无唯一职责、覆盖已迁移”同时成立时进行。
- 新增档位、串行化字段或 GUI 流程时，先更新职责表，再改测试。
