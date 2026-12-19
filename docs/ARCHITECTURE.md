# 架构说明

## 从哪里开始读

| 想了解的流程 | 程序入口 | 接着看 |
| --- | --- | --- |
| 图形界面，日常游玩与课程演示 | [main_gui.cpp](../src/ui/gui/main_gui.cpp) | [主窗口](../src/ui/gui/main_window.cpp) → [布阵页](../src/ui/gui/views/setup_widget.cpp) → [对局页](../src/ui/gui/views/game_widget.cpp) |
| 命令行，终端对局与现场复现 | [main_cli.cpp](../src/ui/cli/main_cli.cpp) | [启动选项](../src/ui/cli/cli_options.cpp)处理种子和路径，[存档菜单](../src/ui/cli/save_menu.cpp)负责存档管理，`game_loop()` 负责对局交互 |
| Botzone，平台对战 | [main_botzone.cpp](../src/ui/botzone/main_botzone.cpp) | [协议转换](../src/ui/botzone/botzone_protocol.cpp) → [AI 决策](../src/ai/ai.cpp) |

三个入口各自处理输入输出。GUI 和 CLI 都用 `core::Game` 保持一整局游戏。
Botzone 在同一进程中保留四子表和本局的[搜索缓存](DESIGN.md#上一手搜过的局面还能用吗)。
每手都从平台发来的棋盘重建局面，交给 AI 选一步。

主窗口用 `QStackedWidget` 切换主页、布阵和对局，三个页面共享[声音、全屏与帮助操作](../src/ui/gui/components/window_actions.h)。
GUI 的[帮助面板](../src/ui/gui/dialogs/help_dialog.cpp)和 CLI 的 `-h` 共用[棋规速查](../src/ui/play_guide.h)，操作说明由各自的界面提供。
布阵页在侧栏用同样的方式切换预设和[自定义表单](../src/ui/gui/components/opponent_editor.cpp)。
切换时保留表单和棋盘，只在开局时准备所选对手需要的文件。

## 一手棋怎样走完

以玩家在 GUI 上掷骰、选子和落子为例。

1. 点“掷骰子”后，`GameWidget` 禁用按钮。定时器到点，`Game::roll_dice()` 生成点数，切到思考阶段。
2. `update_ui()` 根据规则给可选棋子画圈。选中起点后，从 `collect_legal_moves()` 中筛出以它为起点的走法，高亮落点。
3. 再点一格，`on_cell_clicked()` 调用玩家和电脑共用的 `try_move()`，由 `Game::make_move()` 执行走子。点回原格会取消选择。
   [规则允许吃己方棋子](RULES.md)，所以点另一枚己方棋子时，能走就吃，不能走才考虑改选。
4. [对局对象](../src/core/game.cpp)检查是否到了走子阶段，[规则模块](../src/core/rules.cpp)检查这一步是否合法。
   走法合法时，程序在棋盘副本上落子并判胜。分出胜负就结束，否则换边。两种情况都会清除骰点。
5. 走子成功后，`Game` 记下骰点、走法和落子前两格的棋子。[对局记录](../src/ui/gui/components/move_history.cpp)据此显示谁吃了谁。
   对局页刷新棋盘并保存现场快照。如果轮到电脑，定时器会安排电脑掷骰。

主窗口按页面切换配乐，并把普通按钮的按下信号接到[播放器](../src/ui/gui/services/audio_player.cpp)。
掷骰按钮跳过普通按钮声。骰子和棋子的声音由实际掷骰和落子触发，重绘和读档不会重放动作。
miniaudio 在音频线程混音，设备初始化失败时界面仍可下棋。

电脑走棋时，`ai::decide_move()` 只负责选一步。实际落子仍走 `Game::make_move()`。
搜索时，AI 已经从规则模块取得合法走法，推演落子时可以省去重复校验。
在合法的非终局上，只有进角或吃掉对方棋子才可能获胜，搜索只在这两种情况下调用完整判胜。
实际落子每次都完整判胜。两条路径都把结果交给 `settle_after_move()`，由它更新阶段、换边或结束对局，并清除骰点。

CLI 和 Botzone 直接等待选步结果。GUI 里，`GameWidget` 持有对局和一条常驻的工作线程。
新开局或续玩时，[AiWorker](../src/ui/gui/services/ai_worker.cpp) 在这个线程准备对手资源，避免第一次选步时跨线程重复读取权重。
电脑掷出骰点后，界面把局面副本、对手配置和种子交给它选步。
如果存档里电脑已经掷骰，直接用已有点数。界面收到结果且骰点展示完毕后，才由界面线程落子。

对局中打开保存或帮助面板会暂停掷骰和落子计时。电脑可以继续计算，界面暂存结果，关闭面板后恢复计时并继续走棋。
返回主页、开新局或读档会撤销旧任务。界面只接收当前任务的结果，即使重读同一份存档也能识别迟到的走法或错误。
关闭程序时，对局页先通知搜索停止，再等工作线程退出。

## 对局状态机

[GameState](../src/core/game_state.h) 记录当前棋盘和阶段。`Player1` 指发起方，`Player2` 指另一方。
在 GUI 和 CLI 中，人类总是 `Player1`。人类选蓝方时，红方电脑先手。
`phase` 表示接下来要做什么，`current_side` 表示谁来做。进入 `Thinking` 后，
比较 `current_side` 和 `player1_side` 就能决定等待玩家操作还是让电脑走子。

```text
准备新局 → 布阵 → 等待掷骰 → 当前一方思考 → 落子
落子后有胜者 → 终局
落子后无胜者 → 换边 → 等待掷骰
```

| 阶段 | `current_side` | `current_dice` | `winner` | 其他约束 |
| --- | --- | --- | --- | --- |
| `LayOut` | `None` | 无 | `None` | 双方不能同时就绪，允许空盘或部分棋子 |
| `ThrowingDice` | 红或蓝 | 无 | `None` | 双方各至少 1 子，棋盘不得已满足胜利条件 |
| `Thinking` | 红或蓝 | 必须有 1～6 的骰点 | `None` | 同上 |
| `GameOver` | 任意（含 `None`） | 无 | 红或蓝 | 不得双方皆空，`winner` 必须等于 `rules::check_winner` |

布阵结束后双方都应就绪。[局面校验](../src/core/validation.cpp)还检查棋子编号、阵营以及棋盘与胜负是否一致。
`validate_state()` 列出发现的问题，`require_valid_state()` 把这些问题合并成异常。
`Game::load_game()` 校验通过后才替换局面。

## 存档如何接着玩

走子历史归 `Game` 管理。搜索只复制 `GameState`，推演的分支不会带上整局历史。
[存档模块](../src/storage/save_manager.cpp)在同一个 SQLite 事务中写入[对局起点和逐手记录](SAVE_FORMAT.md)，覆盖失败会回滚。
存档列表把 ID 和名称一起交给界面。CLI 将菜单序号映射到对应记录，GUI 将记录保存在列表项中。
读取、改名、删除和确认覆盖都使用 ID。

手动输入名称时，查重和新建在同一写事务内完成。重名时先返回已有记录并释放写锁，等玩家确认后再按原 ID 更新。
如果等待期间原档被删除，即使别人新建了同名存档，覆盖也会失败。
快速保存和现场快照按约定的名称查找槽位，找到后按 ID 更新，找不到时新建。

CLI 和 GUI 在选定对手时就得到一份 [PlayerConfig](../src/ai/config.h)。对局、后台任务和存档共用这套参数。
[对手配置校验](../src/ai/opponent.h)在存取时不读外部文件，开始或继续对局时才加载所需资源。

例如双方各走一手，红方又掷出 3 后保存，读档时会依次执行以下操作。

- `Game::replay()` 从双方布阵完成时恢复骰序，逐手核对点数并调用 `make_move()`。电脑走法已经记下，无需重新搜索。
- 再掷一次并核对是否为 3，停在等待红方走子的阶段。若从中途快照起步，起点自带的骰点直接沿用。
- GUI 在 `enter_game()` 中恢复记录并安排接下来的动作。CLI 打印一次历史后进入 `game_loop()`。

同平台、同构建、同配置和同输入下，可以用 CLI [继续 GUI 的现场快照](USAGE.md#现场快照)。
启用限时搜索时，机器负载会影响选步，见[设计取舍](DESIGN.md)。

## 修改功能时看哪里

| 需要改动 | 位置 | 怎样验证 |
| --- | --- | --- |
| 合法着法与胜负 | `src/core`，只依赖标准库 | [规则对照](../tests/core/core_rules_test.cpp) |
| 电脑算法与档位 | [档位预设](../src/ai/ai.h)和 `src/ai` 各算法，依赖 `core` | [档位测试](../tests/ai/ai_level_test.cpp)和[配对比赛](MATCH.md) |
| 保存和恢复 | `src/core/game.cpp` 重演，`src/storage` 读写 SQLite | [历史校验](../tests/storage/save_history_test.cpp)和[续局骰序](../tests/cli/cli_flow_test.cmake) |
| 棋盘点击与显示 | `src/ui/gui`，使用 Qt Widgets | [布阵](../tests/gui/gui_setup_test.cpp)、[走子](../tests/gui/gui_game_widget_test.cpp)和[状态提示](../tests/gui/gui_status_test.cpp) |
| 平台消息 | `src/ui/botzone`，使用 JSON，独立于 Qt 和 SQLite | [协议测试](../tests/botzone/botzone_protocol_test.cpp)和[程序入口测试](../tests/botzone/botzone_process_test.cmake) |

[构建说明](BUILD.md)列出常用目标。[测试](../tests/README.md)、[基准](BENCHMARK.md)、[配对比赛](MATCH.md)以及[训练器](NTUPLE.md)用于开发验证，玩家运行游戏时无需启动它们。

## 输入与异常处理

- `src/parse` 只依赖标准库。[命令行入口](../src/parse/console_main.cpp)在 Windows 上接收宽字符参数，
  转为 UTF-8 后交给 CLI、配对赛、训练器和打表工具各自的 `run_console()`。其他平台沿用启动参数。
  `parse::Args` 负责拆分选项，各程序自行检查取值。菜单编号从 1 开始，输入错误由 CLI 提示重试。
- 参数非法通常抛 `std::invalid_argument`，操作时序错误抛 `std::logic_error`，坐标越界抛 `std::out_of_range`。
  存档损坏或读写失败通常抛 `std::runtime_error`。
- 界面提示可以纠正的错误。电脑无法继续走棋时，GUI 停止推进并保留现场，CLI 返回主菜单。
- Botzone 把协议错误和内部错误分别写到标准错误，按[协议说明](BOTZONE.md)返回空响应。
