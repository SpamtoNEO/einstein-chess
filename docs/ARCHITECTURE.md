# 架构说明

## 从哪里开始读

| 想了解的流程 | 程序入口 | 接着看 |
| --- | --- | --- |
| 图形界面，日常游玩与课程演示 | [main_gui.cpp](../src/ui/gui/main_gui.cpp) | [主窗口切换页面](../src/ui/gui/main_window.cpp) → [对局页](../src/ui/gui/views/game_widget.cpp) |
| 命令行，终端对局与现场复现 | [main_cli.cpp](../src/ui/cli/main_cli.cpp) | 同文件的 `game_loop()` 负责整局交互，[启动选项](../src/ui/cli/cli_options.cpp)处理种子和路径 |
| Botzone，平台对战 | [main_botzone.cpp](../src/ui/botzone/main_botzone.cpp) | [协议转换](../src/ui/botzone/botzone_protocol.cpp) → [AI 决策](../src/ai/ai.cpp) |

三个入口各自处理输入输出。GUI 和 CLI 都用 `core::Game` 保持一整局游戏。
Botzone 每次只处理一条请求。收到走棋请求时，它从请求重建局面，交给 AI 选一步，回复后退出。

## 一手棋怎样走完

以玩家在 GUI 上掷骰、选子和落子为例。

1. 点“掷骰子”后，`GameWidget` 禁用按钮。定时器到点，`Game::roll_dice()` 生成点数，切到思考阶段。
2. `update_ui()` 根据规则给可选棋子画圈。选中起点后，从 `collect_legal_moves()` 中筛出以它为起点的走法，高亮落点。
3. 再点一格，`on_cell_clicked()` 把起点和落点交给 `Game::make_move()`。点回原格会取消选择。
   [规则允许吃己方棋子](RULES.md)，所以点另一枚己方棋子时，能走就吃，不能走才考虑改选。
4. [对局对象](../src/core/game.cpp)检查是否到了走子阶段，[规则模块](../src/core/rules.cpp)检查这一步是否合法。
   走法合法时，程序在棋盘副本上落子并判胜。分出胜负就结束，否则换边。两种情况都会清除骰点。
5. 界面用落子前的棋盘记录谁吃了谁，刷新棋盘并保存现场快照。如果轮到电脑，定时器会安排电脑掷骰和走子。

电脑走棋时，`ai::decide_move()` 只负责选一步。实际落子仍走 `Game::make_move()`。
搜索过程中，AI 已经从规则模块取得合法走法，可以省去逐手重复校验。
两条路径都用 `settle_after_move()` 判胜和换边。

CLI 用循环等待一整行输入。GUI 收到点击或计时事件才推进一步，玩家在等待期间可以保存或返回主页。
打开保存对话框时暂停计时，关闭后按剩余时间恢复。离开对局、开始新局或读档时取消旧动作。
**AI 计算仍在界面线程同步执行**，定时器只让玩家看清各步变化。

## 对局状态机

[GameState](../src/core/game_state.h) 记录当前棋盘和阶段。`Player1` 指发起方，`Player2` 指另一方。
在 GUI 和 CLI 中，人类总是 `Player1`。人类选蓝方时，红方电脑先手。

```text
准备新局 → 布阵 → 等待掷骰 → 当前一方思考 → 落子
落子后有胜者 → 终局
落子后无胜者 → 换边 → 等待掷骰
```

| 阶段              | `current_side`                | `current_dice` | `winner` | 其他约束                                              |
| ----------------- | ----------------------------- | -------------- | -------- | ----------------------------------------------------- |
| `LayOut`          | `None`                        | 无             | `None`   | 双方不能同时就绪，允许空盘或部分棋子              |
| `ThrowingDice`    | 红或蓝                        | 无             | `None`   | 双方各至少 1 子，棋盘不得已满足胜利条件               |
| `Player1Thinking` | 等于 `player1_side`           | 1~6 必有       | `None`   | 同上                                                  |
| `Player2Thinking` | 红或蓝且不等于 `player1_side` | 1~6 必有       | `None`   | 同上                                                  |
| `GameOver`        | 任意（含 `None`）             | 无             | 红或蓝   | 不得双方皆空，`winner` 必须等于 `rules::check_winner` |

布阵结束后双方都应就绪。[局面校验](../src/core/validation.cpp)还检查棋子编号、阵营以及棋盘与胜负是否一致。
`validate_state()` 列出发现的问题，`require_valid_state()` 把这些问题合并成异常。
`Game::load_game()` 校验通过后才替换局面。

## 存档如何接着玩

[存档模块](../src/storage/save_manager.cpp)负责 SQLite 读写，按[存档格式](SAVE_FORMAT.md)保存局面、AI 档位、随机种子和已掷次数。
只有棋盘还不够。例如保存时玩家已经掷出 3，读档要让玩家接着走这一步，下一次掷骰也要接着原来的序列。

- `Game::restore_rng_state()` 从种子开始重放已掷的次数。AI 用同一个种子和当前局面生成决策所需的随机数。
- GUI 开局和读档都在 `enter_game()` 重置界面、更新快照并检查是否轮到电脑。CLI 读档后直接进入 `game_loop()`。
- 同平台、同构建、同配置和同输入下，可以用 CLI [继续 GUI 的现场快照](USAGE.md#现场快照)。
  Botzone 的限时搜索受机器负载影响，见[设计取舍](DESIGN.md)。

## 修改功能时看哪里

| 需要改动 | 位置 | 怎样验证 |
| --- | --- | --- |
| 合法着法与胜负 | `src/core`，只依赖标准库 | [规则对照](../tests/core_rules_test.cpp) |
| 电脑算法与档位 | [档位预设](../src/ai/ai.h)和 `src/ai` 各算法，依赖 `core` | [档位测试](../tests/ai_level_test.cpp)和[配对比赛](MATCH.md) |
| 保存和恢复 | `src/storage`，使用局面、AI 档位和 SQLite | [存档往返](../tests/storage_roundtrip_test.cpp)和[续局骰序](../tests/cli_flow_test.cmake) |
| 棋盘点击与显示 | `src/ui/gui`，使用 Qt Widgets | [鼠标操作](../tests/gui_game_widget_test.cpp)和[状态提示](../tests/gui_status_test.cpp) |
| 平台消息 | `src/ui/botzone`，使用 JSON，独立于 Qt 和 SQLite | [协议测试](../tests/botzone_protocol_test.cpp)和[程序入口测试](../tests/botzone_process_test.cmake) |

[构建说明](BUILD.md)列出常用目标。[测试](../tests/README.md)、[基准](BENCHMARK.md)、[配对比赛](MATCH.md)以及[训练器](NTUPLE.md)用于开发验证，玩家运行游戏时无需启动它们。

## 输入与异常处理

- `src/parse` 只依赖标准库。`parse::Args` 负责拆分命令行选项，各程序自行检查取值。菜单编号从 1 开始，输入错误由 CLI 提示重试。
- 参数非法通常抛 `std::invalid_argument`，操作时序错误抛 `std::logic_error`，坐标越界抛 `std::out_of_range`。
  存档损坏或读写失败通常抛 `std::runtime_error`。
- 界面提示可以纠正的错误。电脑无法继续走棋时，GUI 停止推进并保留现场，CLI 返回主菜单。
- Botzone 把协议错误和内部错误分别写到标准错误，按[协议说明](BOTZONE.md)返回空响应。
