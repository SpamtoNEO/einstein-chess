# 架构说明

**规则内核与 AI 引擎不依赖界面或存档模块。** 下图用箭头标出各模块的主要调用关系。

```text
  ┌────────────────────┐   ┌──────────────────┐   ┌────────────────────┐
  │    einstein_gui    │   │   einstein_cli   │   │  einstein_botzone  │
  │ (Qt 6 + miniaudio) │   │    (终端交互)    │   │   (JSON 长时运行)  │
  └─────────┬──────────┘   └───────┬─────┬────┘   └─────────┬──────────┘
            ├──────────────────────┘     └──► parse         │
            ├──────────────────────┬────────────────────────┘
            ▼                      ▼
      ┌───────────┐          ┌───────────┐
      │  storage  │─────────►│    ai     │
      │ (SQLite)  │          │ 搜索与评估│
      └─────┬─────┘          └─────┬─────┘
            └──────────┬───────────┘
                       ▼
                 ┌───────────┐
                 │   core    │  棋盘、规则、校验、状态机与重演
                 └───────────┘
```

GUI 和 CLI 还直接调用 `core` 推进对局。`storage` 依赖 `core` 和 `ai`，因为每份存档除了对局记录，还要保存电脑配置。

## 从哪里开始读

| 你想追踪的流程 | 程序入口 | 推荐阅读路径 |
| --- | --- | --- |
| 图形界面（日常游玩与课程演示） | [main_gui.cpp](../src/ui/gui/main_gui.cpp) | [主窗口](../src/ui/gui/main_window.cpp) → [布阵页](../src/ui/gui/views/setup_widget.cpp) → [对局页](../src/ui/gui/views/game_widget.cpp) |
| 命令行（终端对局与现场复现） | [main_cli.cpp](../src/ui/cli/main_cli.cpp) | [启动选项](../src/ui/cli/cli_options.cpp)（种子与路径）→ [存档菜单](../src/ui/cli/save_menu.cpp)（存档管理）→ `game_loop()`（对局交互） |
| Botzone（平台竞技对战） | [main_botzone.cpp](../src/ui/botzone/main_botzone.cpp) | [协议转换](../src/ui/botzone/botzone_protocol.cpp) → [AI 决策](../src/ai/ai.cpp) |

三个入口各自接管 I/O，而对局生命周期的处理方式略有差异：

- **GUI 与 CLI** 均以 `core::Game` 维护一整局的完整状态、随机流与走子历史。
- **Botzone** 作为长时运行进程，在同一进程内常驻四子残局表与本局的[搜索缓存](DESIGN.md#上一手搜过的局面还能用吗)，但每手棋都根据平台发来的最新棋盘即时重建局面，再交给 AI 决策。

在界面组织上，主窗口以 `QStackedWidget` 在主页、布阵页与对局页之间切换，三页共用[声音、全屏与帮助操作](../src/ui/gui/components/window_actions.h)。GUI 的[帮助面板](../src/ui/gui/dialogs/help_dialog.cpp)与 CLI 的 `-h` 共享同一份[棋规速查](../src/ui/play_guide.h)，操作指引则按各自交互方式单独编写。布阵页侧栏以同样的方式在预设列表与[自定义表单](../src/ui/gui/components/opponent_editor.cpp)之间切换：切换时完整保留表单草稿与当前盘面，仅在点击开局时才为最终选定的对手准备所需外部文件。

## 一手棋怎样走完

### 玩家走子链路（以 GUI 为例）

1. **掷骰**：点击“掷骰子”后，`GameWidget` 立即禁用按钮以防重复触发；动画定时器到点时调用 `Game::roll_dice()` 生成点数，并切换至思考阶段。
2. **高亮与选子**：`update_ui()` 依据规则为当前可动棋子描出金圈。点击起点后，界面从 `collect_legal_moves()` 中筛出以该格为起点的合法着法，高亮所有可达落点。
3. **点击落点**：再次点击棋盘格时，`on_cell_clicked()` 调用玩家与电脑共用的 `try_move()`，进而交由 `Game::make_move()` 落子；点回原起点则取消选择。由于[规则允许吃己方棋子](RULES.md)，当玩家点击另一枚己方棋子时，若它本身就是合法落点，会直接将其吃掉；否则才考虑改选它作为新起点。
4. **校验与结算**：[对局对象](../src/core/game.cpp)先核对当前是否处于思考阶段，再由[规则模块](../src/core/rules.cpp)判定着法合法性。校验通过后，程序在棋盘副本上落子并判胜——分出胜负则进入终局，否则交换行棋方；两种分支都会清除当前骰点。
5. **记录与推进**：落子成功后，`Game` 记录本手骰点、起止坐标以及落子前两格上的棋子，[对局记录组件](../src/ui/gui/components/move_history.cpp)据此准确呈现“谁吃了谁”。随后对局页刷新盘面并写入现场快照；若已轮到电脑，则由定时器安排电脑掷骰。

音频方面，主窗口随页面切换背景配乐，并将普通按钮的按下信号接入[音频播放器](../src/ui/gui/services/audio_player.cpp)（掷骰按钮跳过普通按钮声）。掷骰与落子音效仅由真实的对局动作触发，窗口重绘与读档回放不会重放动作音效。底层由 miniaudio 在独立音频线程完成混音，即使系统音频设备初始化失败，界面仍可正常下棋。

### 电脑选步与双路径结算

无论哪方行棋，`ai::decide_move()` 都**只负责选出一步着法**，真正的落子仍然必须经过 `Game::make_move()`。

在搜索树内部推演时，AI 的候选着法已由规则模块生成，推演落子因而可以省去重复的合法性校验；且在合法的非终局盘面上，只有“进角”或“吃掉对方棋子”这两种动作才可能触发胜利，因此搜索仅在这两类动作后调用完整判胜。实际落子则始终执行完整判胜。两条路径最终汇合到 `settle_after_move()`，统一完成阶段更新、换边或终局判定以及清除骰点。

### GUI 异步工作线程与取消机制

CLI 与 Botzone 直接同步等待 `ai::decide_move()` 返回；在 GUI 中，为了避免搜索阻塞事件循环，`GameWidget` 持有对局对象和一条常驻工作线程：

- **按需预热**：新开局或读档续玩时，由[AiWorker](../src/ui/gui/services/ai_worker.cpp)在工作线程中预先加载四子表与权重文件，避免主线程卡顿，也避免首次选步时跨线程重复读盘。
- **异步选步与节奏同步**：电脑掷出骰点后（若读档时电脑已掷骰，则直接沿用已有点数），界面将局面副本、对手配置与随机种子送入工作线程；界面在同时收到选步结果**且**骰点展示动画结束后，才回到主线程执行落子。
- **暂停与取消**：打开保存或帮助窗口时，界面暂停掷骰和落子计时。后台仍可继续计算，界面暂存结果，关闭窗口后再推进对局。
- **识别过期结果**：每次请求都新建一个 [`AiTask`](../src/ui/gui/services/ai_worker.h)。离开对局时，界面设置旧任务的取消标志，并清空当前任务。收到回信时，`on_ai_finished()` 只接受与当前任务指向同一对象的结果。即使玩家重新读入相同的棋局，迟到的旧走法或错误也会被丢弃。
- **安全退出**：关闭程序时，对局页先发出搜索取消信号，再等待工作线程平稳退出。

## 对局状态机

[GameState](../src/core/game_state.h) 封装当前棋盘、阶段与阵营信息。`Player1` 表示发起方，`Player2` 表示对手方；在 GUI 和 CLI 中人类始终是 `Player1`（当人类选蓝方时，红方电脑先手）。`phase` 决定下一步允许执行的动作，`current_side` 决定由哪一方执行——进入 `Thinking` 后，只需比对 `current_side` 与 `player1_side`，即可区分当前应等待人类落子还是调度电脑思考。

```text
  prepare_new_game()        双方 submit_layout()          roll_dice()
 ───────────────────► LayOut ──────────────────► ThrowingDice ──────────► Thinking
                                                      ▲                      │
                                                      │ 落子未分胜负，换边    │ make_move()
                                                      └──────────────────────┤
                                                                             │ 落子分出胜负
                                                                             ▼
                                                                          GameOver
```

| 阶段 | `current_side` | `current_dice` | `winner` | 不变量约束 |
| --- | --- | --- | --- | --- |
| `LayOut` | `None` | 无 | `None` | 双方不可同时就绪；允许空盘或部分已摆棋子 |
| `ThrowingDice` | 红或蓝 | 无 | `None` | 双方各至少留存 1 子；棋盘不得已满足胜利条件 |
| `Thinking` | 红或蓝 | 必为 `1`～`6` | `None` | 同上 |
| `GameOver` | 任意（含 `None`） | 无 | 红或蓝 | 不得双方皆空；`winner` 必须等于 `rules::check_winner()` |

布阵结束后双方均须处于就绪状态。[局面校验](../src/core/validation.cpp)同时核对棋子编号范围、同方唯一性、就绪棋形以及盘面与胜负声明的一致性。`validate_state()` 返回全部违规项列表，`require_valid_state()` 将其汇总为异常抛出；`Game::load_game()` 严格在校验通过后才替换当前局面，保证对局对象绝不陷入半更新的畸形状态。

## 存档如何接着玩

走子历史由 `core::Game` 独自维护，而搜索树仅复制轻量的 `GameState`，推演分支不会背负整局历史。[存档模块](../src/storage/save_manager.cpp)在单个 SQLite 事务内原子性地写入[对局起点与逐手记录](SAVE_FORMAT.md)，任一步失败即整笔回滚。

### 按 ID 定位与并发防覆盖

存档列表同时向界面暴露主键 `id` 与显示名称 `name`：CLI 将菜单编号映射到对应记录，GUI 将记录对象直接绑定在列表项上。**读取、改名、删除与确认覆盖一律以 `id` 定位**，杜绝名称回填错位或不可见字符导致的误操作。

- **手动命名**：名称查重与新记录插入在同一写事务内完成。遇到重名时，先返回已有记录并释放写锁，待玩家二次确认后再按原 `id` 执行更新；若等待期间原存档已被删除，即便期间他人新建了同名存档，本次覆盖也会安全失败。
- **快速保存与现场快照**：按约定槽位名检索记录，命中则按 `id` 更新，未命中则新建。

### 统一对手配置与逐手重演

CLI 与 GUI 在确认对手时即生成统一的 [PlayerConfig](../src/ai/config.h)，界面、后台工作线程与 SQLite 存档共用这套参数。`core::Game` 只管理对局，不保存电脑配置。[对手配置校验](../src/ai/opponent.h)在保存与读取阶段只验证参数语义而不触碰外部文件，直到真正开局或续玩时才按需加载外部资源。

以“双方各走一手，红方随后掷出 `3` 点并保存”为例，读档恢复依次经历以下步骤：

1. `Game::replay()` 从双方布阵完成的起点恢复随机流进度，逐手核对骰点并调用 `make_move()` 落子。普通开局从第一手开始掷骰。若从已掷骰的中途快照开始，第一手沿用快照里的点数。
2. 两手棋都走完后，再掷一次骰子并与 `pending_dice` 中的 `3` 核对。核对通过后，程序停在等待红方落子的 `Thinking` 阶段。
3. GUI 在 `enter_game()` 中恢复右侧走子记录并按当前阶段安排后续动作；CLI 打印一次完整历史后进入 `game_loop()`。

在同平台、同构建、同配置与同输入条件下，可直接用 CLI [接续 GUI 生成的现场快照](USAGE.md#现场快照)。若启用了限时搜索，机器负载波动仍可能影响后续选步，详见[设计取舍](DESIGN.md)。

## 修改功能时看哪里

| 需求变更范围 | 主要维护位置 | 推荐验证方式 |
| --- | --- | --- |
| 合法着法与胜负判定 | `src/core`（仅依赖标准库） | [规则对照测试](../tests/core/core_rules_test.cpp) |
| 电脑算法与预设档位 | [档位预设](../src/ai/ai.h)与 `src/ai` 各算法（仅依赖 `core`） | [档位测试](../tests/ai/ai_level_test.cpp)与[配对比赛](MATCH.md) |
| 存档编解码与重演恢复 | `src/core/game.cpp` 重演，`src/storage` 读写 SQLite | [历史校验](../tests/storage/save_history_test.cpp)与[续局骰序](../tests/cli/cli_flow_test.cmake) |
| 棋盘交互、绘制与界面状态 | `src/ui/gui`（Qt Widgets + miniaudio） | [布阵](../tests/gui/gui_setup_test.cpp)、[走子](../tests/gui/gui_game_widget_test.cpp)与[状态提示](../tests/gui/gui_status_test.cpp) |
| Botzone 协议与进程行为 | `src/ui/botzone`（JSON，独立于 Qt 与 SQLite） | [协议测试](../tests/botzone/botzone_protocol_test.cpp)与[进程入口测试](../tests/botzone/botzone_process_test.cmake) |

常用构建目标见[构建与测试](BUILD.md)。[回归测试](../tests/README.md)、[性能基准](BENCHMARK.md)、[配对比赛](MATCH.md)与[离线训练器](NTUPLE.md)服务于开发验证，普通玩家游玩时无需运行。

## 输入解析与异常处理边界

- **跨平台 UTF-8 命令行入口**：`src/parse` 仅依赖标准库。[命令行入口](../src/parse/console_main.cpp)在 Windows 下以宽字符接收 `argv`，统一转为 UTF-8 后再交给 CLI、配对赛、训练器与残局表生成器的 `run_console()`；其他平台直接沿用原始参数。`parse::Args` 统一负责切分选项与取值，具体语义与范围由各程序自行校验。CLI 菜单编号从 `1` 开始，输入有误时提示重试而不中断会话。
- **异常语义约定**：参数非法通常抛 `std::invalid_argument`，操作时序违背状态机约束抛 `std::logic_error`，坐标越界抛 `std::out_of_range`，存档损坏或文件 I/O 失败通常抛 `std::runtime_error`。
- **界面容错边界**：可纠正的用户输入错误均在界面内温和提示；若电脑因严重异常无法继续行棋，GUI 停止推进并冻结现场供查看详情，CLI 则提示原因并退回主菜单。
- **平台兜底契约**：Botzone 将协议错误与内部异常分流输出至标准错误，并按[协议说明](BOTZONE.md)向标准输出返回空响应后退出。
