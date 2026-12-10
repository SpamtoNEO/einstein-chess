# 架构说明

本文描述模块划分、构建目标、对局状态机与一次回合的调用路径。规则细节见
[棋盘规则](RULES.md)，存档字段见 [存档格式](SAVE_FORMAT.md)，取舍理由见
[设计取舍](DESIGN.md)。

## 1. 分层与依赖

依赖方向是单向的，上层可以依赖下层，下层不反向依赖：

```text
parse           纯 C++17，外部文本 → 程序内的值（严格解析，只依赖标准库）
core            纯 C++17，只用标准库；棋盘、规则、局面校验、对局对象
  ↑
ai              AI 档位、搜索与评估实现，只依赖 core
  ↑
storage         SQLite 封装与存档读写，依赖 core、ai 与第三方 sqlite3
  ↑
ui/gui          Qt Widgets 界面
ui/cli          标准库命令行
ui/botzone      nlohmann/json 协议适配
```

`parse` 与 `core` 是两个互不依赖的底层模块：`core` 管棋盘与规则，`parse` 管“把外部
文本变成值”，任何上层都可以使用 `parse`，它自己只依赖标准库。命令行选项的切分也在
`parse`（`parse::Args`），四个命令行入口只负责给每个选项填值，`argv` 循环只写一遍。

`storage` 是唯一直接接触数据库的模块；`ui` 三个入口互不依赖，各自只依赖 `core`、
`ai`、`storage` 中需要的部分。`core` 不包含任何 Qt、SQLite、JSON 类型，因此可以脱离界面
单独测试，也可以被 Botzone 与基准程序复用。

`ai` 里的 `SearchKind` 枚举其实描述的是“谁来决策”：它既包含 `random`、`greedy`、
`defense` 这三种不做搜索的对手池基线，也包含三种搜索。名字沿用自只有搜索的时候，
后续单独改名为“决策者种类”，本轮不动它，避免无谓的改名噪声。基线策略只用于配对赛
的对照组，界面档位表 `kLevelPresets` 里没有它们。

## 2. 目录与构建目标

| 目标                        | 类型   | 源目录           | 直接依赖                             |
| --------------------------- | ------ | ---------------- | ------------------------------------ |
| `einstein_core`             | 静态库 | `src/core`       | 标准库                               |
| `einstein_parse`            | INTERFACE | `src/parse`      | 标准库                               |
| `einstein_ai`               | 静态库 | `src/ai`         | `core`                               |
| `einstein_storage`          | 静态库 | `src/storage`    | `core`、`ai`、`sqlite3`              |
| `einstein_cli`              | 可执行 | `src/ui/cli`     | `core`、`ai`、`storage`、`parse`     |
| `einstein_gui_lib`          | 静态库 | `src/ui/gui`     | `core`、`ai`、`storage`、Qt6 Widgets |
| `einstein_gui`              | 可执行 | `src/ui/gui`     | `gui_lib`、Qt6                       |
| `einstein_botzone_protocol` | 静态库 | `src/ui/botzone` | `core`、`ai`、nlohmann/json          |
| `einstein_botzone`          | 可执行 | `src/ui/botzone` | `botzone_protocol`                   |
| `einstein_benchmark`        | 可执行 | `benchmarks`     | `core`、`ai`、`parse`                |
| `einstein_match`            | 可执行 | `benchmarks`     | `core`、`ai`、`parse`                |
| `einstein_train_ntuple`     | 可执行 | `tools`          | `core`、`ai`、`parse`                |

测试目标由 `tests/CMakeLists.txt` 按用例逐个创建，命名规则是 `test_<用例名>`，与被测库的对应关系
也写在该文件里。构建目标之间的完整依赖关系以各级 `CMakeLists.txt` 为准。

GUI 拆成静态库加薄入口有两个原因：测试要链接 `gui_lib` 而不需要 `main()`；`einstein_gui`
在 Release 下用 `WIN32_EXECUTABLE` 去掉控制台窗口，Debug 下保留控制台方便看 `qDebug`。

## 3. 对局状态机

局面用 `core::GameState` 表示，阶段是 `core::Phase`。五个阶段与其余字段的组合由
`core::validate_state` 约束：

| 阶段              | `current_side`                | `current_dice` | `winner` | 其他约束                                              |
| ----------------- | ----------------------------- | -------------- | -------- | ----------------------------------------------------- |
| `LayOut`          | `None`                        | 无             | `None`   | 双方不得同时 ready；允许空棋盘或部分棋子              |
| `ThrowingDice`    | 红或蓝                        | 无             | `None`   | 双方各至少 1 子；棋盘不得已满足胜利条件               |
| `Player1Thinking` | 等于 `player1_side`           | 1~6 必有       | `None`   | 同上                                                  |
| `Player2Thinking` | 红或蓝且不等于 `player1_side` | 1~6 必有       | `None`   | 同上                                                  |
| `GameOver`        | 任意（含 `None`）             | 无             | 红或蓝   | 不得双方皆空；`winner` 必须等于 `rules::check_winner` |

`Player1` 与 `Player2` 是“发起方 / 另一方”的角色名，不是固定的红蓝：GUI 与 CLI 里人类固定占
`player1_side`，AI 占另一方；人类选蓝时全部分支照常成立。

允许的阶段转换只有下面五条，其他路径都会被状态机守卫拒绝：

```text
prepare_new_game()              → LayOut
双方 submit_layout() 完成        → ThrowingDice（先手固定红方）
roll_dice()                     → Player1Thinking 或 Player2Thinking
apply_move_and_settle() 无胜者   → 换边并回到 ThrowingDice
apply_move_and_settle() 有胜者   → GameOver
```

`Game::load_game()` 在校验并拷贝外部局面之前会再跑一次 `require_valid_state`：存档来自磁盘，
不能假设调用方已经校验过；校验失败时对局对象保持原局面。

## 4. 一次回合的调用路径

人类回合：

1. 点击“掷骰子” → 按钮禁用并改文案 → `roll_delay_ms_` 后由 `roll_timer_` 调用
   `Game::roll_dice()`；
2. `update_ui()` 按 `current_dice` 高亮可动棋子，棋盘只接受这两类点击：换选起点、确认落点；
3. 确认落点 → `Game::make_move()` → 追加历史 → 若未终局，`after_move_delay_ms_`
   后把回合交给 AI。

AI 回合：

1. `ai_timer_` 到点 → `Game::roll_dice()` → `think_delay_ms_` 后调用
   `ai::decide_move()`；
2. `Game::make_move()` → `update_ui()`，回合交回人类。

三段的默认值写在 `GameWidget` 的成员声明处；它们都由成员 `QTimer` 承担，而不是
`QTimer::singleShot`：开新局或读档时
必须能取消上一局已经排队的回调。保存对话框打开期间，两个定时器按剩余时间暂停，关闭后恢复，
保证“点击保存时看到的局面”就是存进库里的局面。

## 5. 着法生成与结算各只有一份实现

`core::rules::collect_legal_moves(const rules::RulesView&)` 按固定顺序生成当前回合的全部合法着法，
返回固定容量的 `LegalMoveList`。`RulesView` 只含棋盘、行棋方与骰点，不包含阶段、胜者或布阵
标志；顺序是调用契约：先按 `selectable_ids_for` 的编号顺序，再按 `find_piece` 的位置，最后按
红/蓝方向表。AI 的固定种子复现依赖它，顺序本身写在 `core::rules::collect_legal_moves` 的注释里。

“落子 → 判胜 → 换手 → 清骰”的结算过程只在 `src/core/game.cpp` 的匿名
`settle_after_move()` 中维护一份。公共入口 `core::apply_move_and_settle(const GameState&, Pos, Pos)`
先调用校验版 `rules::apply_move`；AI 热路径在已经由 `collect_legal_moves` 生成着法后调用
`core::detail::apply_legal_move_and_settle`，跳过重复校验，但结算仍走同一函数。这样
GUI、CLI、Botzone 与搜索不会各自维护一套“走完子之后怎么变”的逻辑。胜负条件与优先级见
[棋盘规则](RULES.md) 第 6 节。

## 6. 校验分层

五层校验各管一段，互不重复：

| 层         | 位置                        | 职责                                               | 失败表现               |
| ---------- | --------------------------- | -------------------------------------------------- | ---------------------- |
| 着法枚举   | `rules::collect_legal_moves` | 按固定顺序生成全部合法着法                         | 无合法着法时为空列表   |
| 每手合法性 | `rules::check_move`         | 边界、起点归属、是否可动、方向                     | 返回中文原因字符串     |
| 局面一致性 | `core::validate_state`      | 字段值域、阶段与字段组合、棋盘编号、胜负与阶段一致 | 返回 `StateIssue` 列表 |
| 抛出边界   | `core::require_valid_state` | 把问题列表拼成一条 `std::invalid_argument`         | 抛异常                 |
| 存档边界   | `storage` 写读两端          | 格式、数值范围、档位必填，再转交 `validate_state`  | 抛异常，不写库         |

`validate_state` 只读不抛，因此可以一次报告全部问题；`require_valid_state` 才负责把问题变成
异常。GUI 与 CLI 在用户操作的边界上捕获这些异常并转成提示，不让异常穿出事件循环或 `main`。

## 7. 线程与异常约定

- 全部代码在单线程里运行：AI 是同步计算，GUI 只用定时器把同步计算切成三段，避免一次点击
  之内连续做“掷骰 + 思考 + 落子”。
- `core`、`ai`、`storage` 的错误一律用异常报告：参数非法抛 `std::invalid_argument`，
  违反对象状态或调用时序抛 `std::logic_error`，外部数据或 I/O 失败抛 `std::runtime_error`，
  坐标越界抛 `std::out_of_range`；`what()` 为中文。
- 用户输入的格式错误不算异常：`parse::*` 返回 `std::optional`，调用方提示后重新询问；
  菜单编号按 1 起算，`cli::menu_number` 返回用户看到的编号，调用方取下标时减一。
- GUI 在每个用户动作的入口捕获异常：可以恢复的用 Toast 提示，无法继续的进入“对局异常”中止态，
  只改界面、不改局面。
- Botzone 入口把协议错误与内部错误分开：前者是 `ProtocolError`，后者是其他 `std::exception`，
  两者都只写 stderr 并输出空响应，退出码保持 0。

## 8. 平台分支

平台差异只出现在两处，都不影响规则与存档格式：

- **源码分支**：`src/ui/cli/main_cli.cpp` 用 `#ifdef _WIN32` 打开 Windows 控制台代码页，
  让 UTF-8 中文提示在终端正常显示。
- **构建分支**：`src/ui/gui/CMakeLists.txt` 的 `WIN32_EXECUTABLE "$<CONFIG:Release>"`，
  Release 使用 Windows GUI 子系统、双击不附带控制台窗口，Debug 保留 Console 子系统以便
  查看日志与调试输出。

其余源码不区分平台。

## 9. 随机流与复现

两个随机源、一份种子：

- 骰子由 `core::Game` 持有的 `std::mt19937` 产生，种子来自命令行 `--seed` 或
  `std::random_device`；`Game::seed()` 与 `Game::roll_count()` 暴露当前随机流的起点。
- AI 不保存任何跨调用的随机状态：`ai::set_random_seed()` 只记录种子，每次决策按
  “种子 + 当前局面”重新构造引擎，因此同一局面的重复评估给出同一手。
- 存档记录档位、种子与已掷次数；读档时 `Game::restore_rng_state()` 用
  按 `rolls` 次数重放掷骰把骰序推进到存档位置，再按种子重置 AI。读档之后继续对局，
  骰序与不读档时完全一致，不需要命令行参数参与复现。
- 复现的边界：同一构建、同一平台的同一串输入（新局或同一存档）结果一致；AI 评估使用
  `double`，跨编译器的浮点差异不在保证范围内。
- GUI 没有控制台，因此每次状态变化后把同一份数据写进 `einstein_scene.db` 的固定槽位
  `scene`；开发者用 `einstein_cli --db einstein_scene.db` 读档即可接管现场，快照写失败
  只告警、不打断对局。
- 搜索预算的口径：**可复现承诺只覆盖 `time_budget_ms == 0` 的配置**。产品侧（GUI 档位、命令行对局、存档回放）一律只给固定深度，因此同一局面的重复评估给出同一手。`time_budget_ms` 只由知道平台限额的调用方填写——当前唯一的调用方是 Botzone 适配层，它换来的是一手棋用满 800 ms（平台限额 1 秒，余量留给进程启动与读写）；代价是同一局面在机器快慢不同、负载不同时会停在不同的完整深度。`tests/ai_level_test.cpp` 断言每个界面档位的 `time_budget_ms` 为 0，防止时钟从适配层渗进产品配置。

## 10. 抽离与复用的判断准则

复制粘贴不是问题，两份慢慢分叉才是。要不要抽成公共代码，按下面三条判断，满足才动手：

1. **消费者至少两个**：只有一个调用点时，它就留在调用点旁边，等第二个出现再抽。
2. **契约已经稳定**：行为被测试或文档锁定、不会再因为一两次试验就改形状。
3. **不引入新概念**：复用不能要求读者先理解一套新框架（注册表、回调表、模式字符串）。

由此得到两条机械可查的约定，`tools/check_repo.cmake` 会直接拦截：

- `src/parse` 只依赖标准库与同目录头文件，不得 include `core/`、`ai/`、`ui/` 或第三方库；
  它一旦依赖别人，就无法再作为“谁都能用”的底层。
- 命令行参数只能经 `parse::Args` 切分，产品与工具入口不得出现 `argv[`：切词、`--选项=值`
  与缺值判定各写一遍，下一处必然会漏掉其中一种。

按同样标准**刻意不抽**的东西：布阵字面量的语义（`parse::separated_integers` 只负责按分隔符
切数字，`1`~`6` 排列的判定仍留在 `benchmarks`，因为“布阵文本”只属于匹配工具）、
`tools/ntuple_train.cpp` 的进度输出（纯排版），以及各入口自己的报错文案（面向用户的措辞，
属于该程序的面子，不是公共契约）。


