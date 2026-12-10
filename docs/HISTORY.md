# 缺陷台账

本文记录已经修复、且值得留下证据的缺陷：每条一个稳定锚点，说明当时的现象、触发方式、
根因、修复提交与回归用例。代码注释与测试需要引用历史缺陷时，引用锚点而不是数字编号。

- 锚点是本文的条目键，写成 `#board-remainder-click` 这样的形式，可在链接里直接跳转。
- “修复”列给出提交号，可用 `git show <提交号>` 查看完整改动。
- “来源”列指向不随仓库分发的外部材料（测试报告、评审记录），仅作追溯线索；
  事实以提交与测试为准，材料里的行号与提法可能随仓库演进而失配。

## 索引

| 锚点                                                       | 一句话                           |
| ---------------------------------------------------------- | -------------------------------- |
| [`#board-remainder-click`](#board-remainder-click)         | 棋盘余数像素算出越界坐标         |
| [`#cli-empty-dice`](#cli-empty-dice)                       | AI 走子后读已清空的骰点          |
| [`#gui-status-empty-dice`](#gui-status-empty-dice)         | 思考阶段无骰点时读空 optional    |
| [`#gui-load-stuck`](#gui-load-stuck)                       | 载入“电脑思考中”的存档后永久卡住 |
| [`#gui-ai-error-stuck`](#gui-ai-error-stuck)               | 电脑回合异常后停在思考中         |
| [`#gui-roll-button-stuck`](#gui-roll-button-stuck)         | 掷骰异常后按钮永久禁用           |
| [`#gui-dialog-outside-try`](#gui-dialog-outside-try)       | 存档对话框在异常边界之外构造     |
| [`#gui-stale-timer`](#gui-stale-timer)                     | 上一局的延迟回调落到新局         |
| [`#gui-toast-fade`](#gui-toast-fade)                       | Toast 没有淡入淡出               |
| [`#gui-combo-font-warning`](#gui-combo-font-warning)       | 算法下拉框展开时打印字体警告     |
| [`#gui-new-game-exception`](#gui-new-game-exception)       | 开局异常穿出菜单回调             |
| [`#storage-bind-ignored`](#storage-bind-ignored)           | SQLite 参数绑定失败被忽略        |
| [`#save-unchecked-state`](#save-unchecked-state)           | 存档字段各自合法但组合不可能     |
| [`#core-invariant-gaps`](#core-invariant-gaps)             | 公共 API 不强制阶段顺序          |
| [`#save-level-overflow`](#save-level-overflow)             | 档位溢出被当成缺少档位           |
| [`#layout-save-unrecoverable`](#layout-save-unrecoverable) | 布阵阶段的存档读不回来           |
| [`#save-level-unvalidated`](#save-level-unvalidated)       | 写入端不校验档位                 |
| [`#seed-not-affecting-dice`](#seed-not-affecting-dice)     | `--seed` 只影响 AI，骰子仍随机   |
| [`#cli-db-open-crash`](#cli-db-open-crash)                 | 存档库打不开时异常穿出 main      |
| [`#cli-db-non-ascii`](#cli-db-non-ascii)                   | 中文 --db 路径启动即崩溃         |
| [`#cli-eof-loop`](#cli-eof-loop)                           | stdin 关闭后菜单无限刷屏         |
| [`#cli-eof-after-ai`](#cli-eof-after-ai)                   | 终局前 stdin 结束会跳过结算展示  |
| [`#botzone-invalid-piece`](#botzone-invalid-piece)         | 非法棋子编号被当作真实棋子       |
| [`#botzone-int-truncation`](#botzone-int-truncation)       | 超大整数被静默截断               |
| [`#ai-shared-rng`](#ai-shared-rng)                         | 随机源不可复现且跨线程共享       |
| [`#win-rate-truncated`](#win-rate-truncated)               | 竞速表的概率行和小于 1           |
| [`#ntuple-train-depth-ignored`](#ntuple-train-depth-ignored) | 训练器 --depth 解析后没有生效    |
| [`#ntuple-invalid-float`](#ntuple-invalid-float)           | 非有限学习率写出 NaN 权重         |
| [`#ntuple-train-help-exit`](#ntuple-train-help-exit)       | 训练器 --help 被当成参数错误      |
| [`#rng-restore-discard`](#rng-restore-discard)             | 读档用 discard 与掷骰分布不等价   |
| [`#enum-underlying-type`](#enum-underlying-type)           | 枚举越界转换是未定义行为         |
| [`#ci-format-tools`](#ci-format-tools)                     | CI 格式检查漏掉 tools            |
| [`#ready-invariant-missing`](#ready-invariant-missing)     | 思考局面可以未就绪               |
| [`#gui-layout-snapshot`](#gui-layout-snapshot)             | 布阵阶段快照消耗唯一告警         |
| [`#cli-dice-not-shown`](#cli-dice-not-shown)               | 读档接续思考时不显示已掷骰点     |
| [`#cli-plus-sign`](#cli-plus-sign)                         | CLI 参数解析接受前导加号         |
| [`#prepare-new-game-rng`](#prepare-new-game-rng)           | 新局沿用上一局已消耗的随机流     |
| [`#benchmark-error-denominator`](#benchmark-error-denominator) | 异常局稀释基准胜率           |
| [`#collect-negative-cast`](#collect-negative-cast)         | 负坐标先转 `size_t` 再判越界     |
| [`#pair-block-shard-key`](#pair-block-shard-key)           | 分片组号重复把配对块并成一块     |
| [`#weights-silently-ignored`](#weights-silently-ignored)   | 不存在的权重文件被静默忽略       |
| [`#save-enum-clamp`](#save-enum-clamp) | 越界枚举被静默窄化 |
| [`#botzone-input-unbounded`](#botzone-input-unbounded) | 平台输入没有上限 |
| [`#layout-ready-unvalidated`](#layout-ready-unvalidated) | 布阵就绪后的棋形无人校验 |
| [`#both-sides-finish`](#both-sides-finish) | 双方同时占角被判红方胜 |
| [`#cli-help-unreachable`](#cli-help-unreachable) | `-h` 走不到、`--` 无法终止选项 |
| [`#gui-load-partial-mutation`](#gui-load-partial-mutation) | 读档失败时档位已被改掉 |
| [`#baseline-contract-mismatch`](#baseline-contract-mismatch) | 三个基线对空着法处理不一致 |
| [`#graph-float-boundary`](#graph-float-boundary) | 图搜索的胜率边界用 `float` 舍入 |
| [`#graph-dfs-starved`](#graph-dfs-starved) | 图搜索的待展开集合是后进先出 |
| [`#mcts-uniform-expansion`](#mcts-uniform-expansion) | MCTS 展开时忽略先验 |
| [`#config-validation-incomplete`](#config-validation-incomplete) | 只校验期望搜索的参数 |
| [`#ntuple-duplicate-cell`](#ntuple-duplicate-cell) | n-tuple 有两组重复、`(4,0)` 未覆盖 |

## 对局与存档

### `#board-remainder-click` 棋盘余数像素算出越界坐标

- **现象**：点击棋盘最右或最下 1~2 像素宽的区域，进程立即终止（退出码 134），对局无法继续。
- **触发**：402×402 窗口下点击 `(400, 200)`：棋盘绘制区是 400×400，右侧多出 2 像素。
- **根因**：命中检测与绘制各算一次几何尺寸，检测用 `min(width, height)`（402），绘制用
  `cell_size * 5`（400）；余数像素除以 80 得到行或列 5，越界坐标被送进 `Board::at`。
- **修复**：`aec4d76` 抽出 `BoardGeometry compute_geometry()`，命中检测改用 `span = cell_size * 5`
  并显式拒绝 `>= kSize` 的下标；`on_cell_clicked` 增加同样的边界检查。
- **回归**：`board_geometry`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 1 条。

### `#save-unchecked-state` 存档字段各自合法但组合不可能

- **现象**：GUI 读档后永久卡住；CLI 读档后抛「AI 无路可走！」。
- **触发**：把元数据写成 `1 1 3 1 0 1 1`（发起红、当前红、阶段为 Player2 思考、骰点 1）
  或 `1 0 3 1 0 1 1`（当前方为空）。
- **根因**：反序列化只校验单个字段的值域，不校验阶段与当前方、骰点、棋盘胜负的组合一致性。
- **修复**：`f7b591c` 把 `core::validate_state` 接入读写两端；`aec4d76` 先加两条手工检查，
  `32aa7b0` 去掉重复检查。
- **回归**：`state_validation`、`storage_roundtrip`。
- **来源**：外部评审记录（2026-11-25）第 1 条。

### `#core-invariant-gaps` 公共 API 不强制阶段顺序

- **现象**：可以重复提交布阵、替非当前方走子、在终局后改棋盘，`Game` 进入自相矛盾的状态。
- **触发**：绕过界面直接调用 `prepare_new_game()`、`submit_layout()`、`roll_dice()`、
  `make_move()`、`load_game()`。
- **根因**：`Game` 的每个方法只检查自己需要的最小条件，没有统一的阶段约束。
- **修复**：`aee4b6a` 为五个入口补齐阶段检查，并新增 `game_state_guard` 覆盖非法调用。
- **回归**：`game_state_guard`。
- **来源**：外部评审记录（2026-11-25）第 2 条。

### `#collect-negative-cast` 负坐标先转 `size_t` 再判越界

- **现象**：没有用户可见异常；但候选着法生成依赖 `is_in_bounds` 拒绝超大值，代码读者
  需要跨函数才能确认负坐标不会被当成合法格子。
- **触发**：蓝方棋子在 `x=0` 向左、或红方棋子在 `y=0` 向上生成候选着法时，`nx`/`ny` 为负。
- **根因**：`collect_legal_moves` 先把负 `int` 转成 `size_t` 再构造 `Pos`，安全性依赖
  `is_in_bounds` 的上界比较。
- **修复**：先在整数域检查 `nx`/`ny` 是否落在 `[0, Board::kSize)`，再构造 `Pos`。
- **回归**：`core_rules` 的合法着法全集与顺序断言。
- **来源**：CODE_REVIEW1 P3-6。

### `#seed-not-affecting-dice` `--seed` 只影响 AI，骰子仍随机

- **现象**：`--seed 42` 连续跑两局，骰子点数不同；读档继续后骰序与 AI 决策也接不上，
  命令行与文档承诺的“复现同一局”不成立。
- **触发**：带 `--seed` 开新局并记录骰点；或保存一局后读档继续。
- **根因**：骰子随机源在 `core::Game` 构造里直接用 `std::random_device`，参数只播种了 AI；
  存档既不记录种子，也不记录已掷骰次数，读档无法回到同一位置。
- **修复**：`efa0fe8` 让 `Game` 支持显式种子并计数掷骰；`319f7b0` 让 CLI 用同一棵种子
  同时播种两个随机源并打印本局种子；`4bb488f` 让 AI 只由“种子 + 局面”决定；
  存档追加随机种子与已掷次数（见 [存档格式](SAVE_FORMAT.md)）。
- **回归**：`game_seed`、`ai_level`、`save_level`。
- **来源**：代码审查（2026-11-27，基线 `f3942aa`）第 1 条。

### `#layout-ready-unvalidated` 布阵就绪后的棋形无人校验

- **现象**：`LayOut` 阶段一方宣布就绪后，棋盘可以不是本方布阵区里完整的 6 子棋形；
  读档能把这种局面带进对局。
- **触发**：手工构造存档，或界面异常中断后残留的状态。
- **根因**：`validate_state` 只校验阶段与骰点，没有校验“已就位一方的布阵区”。
- **修复**：`42db5fb` 新增 `validate_ready_layout`，在 `LayOut` 分支调用；空棋盘与部分布阵
  仍然放行。
- **回归**：`state_validation_test` 的“已就位一方棋形完整”，以及同文件的空/部分布阵用例。
- **来源**：`CODE_REVIEW_DEEPSEEK.md` P1-1（2026-12-10）。

### `#both-sides-finish` 双方同时占角被判红方胜

- **现象**：红蓝同时占角时 `check_winner` 返回红方，胜负取决于检查顺序而不是局面。
- **触发**：手工构造的终局局面（正常规则下几乎不可能由对局产生）。
- **根因**：先查红方目标角并立即返回，没有先判断“两边都到”。
- **修复**：`7ae5439` 双方都占角时返回 `Side::None`。
- **回归**：`core_rules_test` 的“双方同时占角无胜者”。
- **来源**：`CODE_REVIEW_GLM.md` L-5、`CODE_REVIEW_KIMI.md` P2-03（2026-12-10）。

## 图形界面

### `#gui-load-stuck` 载入“电脑思考中”的存档后永久卡住

- **现象**：读档后状态栏显示轮到电脑，但电脑不掷骰、不走子，只能返回主页。
- **触发**：保存一局在 `Player2Thinking` 阶段的存档，回主菜单再读取。
- **根因**：`handle_ai_turn()` 只处理 `ThrowingDice` 一个分支，其他阶段直接返回。
- **修复**：`aec4d76` 按 `phase` 分派：掷骰阶段先掷骰，思考阶段直接要着法。
- **回归**：`gui_reconcile`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 3 条。

### `#gui-status-empty-dice` 思考阶段无骰点时读空 optional

- **现象**：进入对局或读档后界面刷新中止，窗口卡死。
- **触发**：构造 `phase` 为思考阶段、`current_dice` 为空的局面。
- **根因**：状态栏拼接骰点文案时直接解引用 optional，没有判空。
- **修复**：`aec4d76` 先判空，有值显示数字、无值显示 `?`。
- **回归**：`gui_status`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 4 条。

### `#gui-ai-error-stuck` 电脑回合异常后停在思考中

- **现象**：电脑回合抛异常后，界面停在「电脑思考中」，棋盘与掷骰都不可用。
- **触发**：构造电脑无法走子的局面（例如无合法着法）。
- **根因**：捕获异常后只写日志，没有把界面恢复到可操作状态。
- **修复**：`4e8a3de` 让异常进入“对局异常”中止态：停定时器、禁用棋盘与掷骰、保留原局面等待返回主页。
- **回归**：`gui_reconcile`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 9 条。

### `#gui-roll-button-stuck` 掷骰异常后按钮永久禁用

- **现象**：掷骰失败一次后，“掷骰子”按钮一直灰着，对局无法继续。
- **触发**：在非掷骰阶段触发一次掷骰（界面时序错乱，或读档后状态不一致）。
- **根因**：点击时先禁用按钮，异常路径没有恢复按钮与文案。
- **修复**：`aec4d76` 在异常分支恢复按钮状态并提示原因。
- **回归**：`gui_status`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 8 条。

### `#gui-dialog-outside-try` 存档对话框在异常边界之外构造

- **现象**：打开“保存”或“读取存档”时，数据库异常直接终止进程。
- **触发**：`einstein_save.db` 存在但不可读，或表被同名对象占用。
- **根因**：`SaveLoadDialog` 的构造函数会查库，而它被放在 `try` 之外创建。
- **修复**：`8555743` 把对话框构造移进 `try`，失败时提示并保持界面可用。
- **回归**：`gui_dialogs`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 6 条。

### `#gui-stale-timer` 上一局的延迟回调落到新局

- **现象**：人类走子后 500 ms 内点“返回主页”并开新局，新局会突然自动掷骰或自动走子。
- **触发**：走子后立刻读档或重开，且上一次的回调尚未触发。
- **根因**：延迟用 `QTimer::singleShot` 排队，没有句柄可以取消。
- **修复**：`9422138` 使用成员 `QTimer`，开新局与读档前调用 `cancel_pending_actions()`；
  保存对话框按剩余时间暂停与恢复。
- **回归**：`gui_reconcile`（150/150 ms 延迟配 250 ms 观察窗）。
- **来源**：无。

### `#gui-toast-fade` Toast 没有淡入淡出

- **现象**：提示框瞬现瞬隐，透明度动画不生效。
- **触发**：任意会弹 Toast 的操作（保存成功、非法点击）。
- **根因**：对子控件调用 `QWidget::setWindowOpacity` 只对顶层窗口生效。
- **修复**：`9422138` 用容器叠加内层文字控件，透明度用 `QGraphicsOpacityEffect` 作用在容器上。
- **回归**：`toast_fade`。
- **来源**：无。

### `#gui-combo-font-warning` 算法下拉框展开时打印字体警告

- **现象**：启动 GUI 后点开算法下拉框，stderr 打印 `QFont::setPointSize: Point size <= 0 (-1),
  must be greater than 0`；功能不受影响，启动、布阵对话框与对局页本身都不打印。
- **触发**：打开布阵对话框，展开算法下拉框的候选列表。
- **根因**：样式表给 `QComboBox` 写的是像素字号（`14px`），Qt 把它记成像素字号有效、`pointSize()`
  为 -1；弹出层继承这份字体并再次按点字号套用，于是触发 `QFont::setPointSize(-1)`。
- **修复**：`5d6da25` 把该规则改为 `font-size: 10.5pt`（96 DPI 下与 14px 等值），并在样式表
  注释里写明单位要求。
- **回归**：`gui_style`。
- **来源**：无。

### `#gui-new-game-exception` 开局异常穿出菜单回调

- **现象**：从主菜单点“开始新游戏”后，若开局路径抛异常（例如快照库所在目录不可写），
  异常穿出按钮回调，进程直接退出，玩家看不到任何提示。
- **触发**：`GameWidget::start_new_game` 在构造对局、写现场快照时抛 `std::exception`。
- **根因**：主菜单的“开始新游戏”lambda 没有异常边界，`start_new_game` 的失败直接冒到 Qt 事件循环。
- **修复**：`5ec8bf1` 把 `start_new_game` 与页面切换包进 `try/catch(std::exception)`，失败弹
  “开局失败”对话框并留在菜单页。
- **回归**：`gui_start_guard` 注入标准异常与未知异常，验证异常不穿出回调、错误文案交给界面；
  模态对话框与实际落盘失败仍不在自动化范围内。
- **来源**：代码审查（2026-11-27，基线 `f3942aa`）低 1 条。

### `#gui-load-partial-mutation` 读档失败时档位已被改掉

- **现象**：读档先提交档位、再换局面；局面校验失败时档位停在新值，界面与实际状态不一致。
- **根因**：提交顺序写反，没有把“换局面”做成先构造后交换。
- **修复**：`7ae5439` 先构造并校验新局面，成功后才提交档位。
- **回归**：无自动化用例：Qt 控件没有暴露档位读取；修复把档位提交放在 `core::Game`
  构造成功之后，靠提交顺序保证。
- **来源**：`CODE_REVIEW_GEMINI.md`（2026-12-10）。

## 存储

### `#storage-bind-ignored` SQLite 参数绑定失败被忽略

- **现象**：绑定失败时语句继续执行，写入的值可能是上一轮残留或空值，读档得到不完整数据。
- **触发**：传入超长字符串，或在语句生命周期之外调用绑定。
- **根因**：`sqlite3_bind_*` 的返回码全部丢弃。
- **修复**：`aec4d76` 统一走 `check_bind()`，非 `SQLITE_OK` 抛异常。
- **回归**：`storage_bind`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 11 条。

### `#save-level-overflow` 档位溢出被当成缺少档位

- **现象**：尾部档位写成超长数字时，读档静默使用默认档，保存时的档位丢失。
- **触发**：构造末尾档位为 30 个 9 的数据串。
- **根因**：流提取把溢出置为 `failbit`，判断 `!iss.eof()` 时误判为“读到结尾”，仍以默认档继续。
- **修复**：`3ffa578` 改用 `from_chars` 并检查完整消费与溢出。
- **回归**：`save_level`。
- **来源**：外部审查（基线 `32853af`）第 2 条。

### `#layout-save-unrecoverable` 布阵阶段的存档读不回来

- **现象**：布阵阶段可以存档，但 CLI 与 GUI 都没有恢复布阵的流程，读档后卡住或以空阵营继续。
- **触发**：布阵未确认时存档，再读档。
- **根因**：存储层只校验字段，允许 `LayOut`；应用层没有对应的续接路径。
- **修复**：`3ffa578` 在写入与读取两端都拒绝 `LayOut`。
- **回归**：`save_level`、`storage_roundtrip`。
- **来源**：外部审查（基线 `32853af`）第 3 条。

### `#save-level-unvalidated` 写入端不校验档位

- **现象**：`save_game()` 接受任意整数档位，写出的存档自己读不回。
- **触发**：调用 `save_game(name, state, static_cast<ai::Level>(99))`。
- **根因**：写入前没有校验档位是否属于 `kAllLevels`。
- **修复**：`3ffa578` 写入前用 `ai::is_valid_level` 拒绝。
- **回归**：`save_level`。
- **来源**：外部审查（基线 `32853af`）第 4 条。

### `#save-enum-clamp` 越界枚举被静默窄化

- **现象**：存档里 `Side`/`Phase` 写成 257、300 这类值时，`static_cast` 按 `uint8_t` 窄化成
  1、44，读出一个看似合法的局面，而不是报错。
- **触发**：手工改写存档，或旧版本写出的越界值。
- **根因**：先转换后使用，没有先按整数范围校验再转换。
- **修复**：`42db5fb` 在读入时先按底层整数范围校验，越界即报“数值越界”。
- **回归**：`storage_roundtrip_test` 的“先手方越界”“当前方越界”“阶段越界”三例。
- **来源**：`CODE_REVIEW_DEEPSEEK.md` P1-2（2026-12-10，基线 `6b6d1e1`）。

## 命令行

### `#cli-empty-dice` AI 走子后读已清空的骰点

- **现象**：每次电脑走子后进程中止（断言失败），CLI 对局无法进行。
- **触发**：开始一局，等电脑回合自动走子。
- **根因**：`Game::make_move()` 结算时把 `current_dice` 置空，调用方随后仍解引用
  `*current_dice` 打印点数。
- **修复**：`aec4d76` 在走子前把点数存进局部变量，打印使用副本。
- **回归**：`cli_session`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 2 条。

### `#cli-db-open-crash` 存档库打不开时异常穿出 main

- **现象**：启动 CLI 时存档库不可打开，进程以退出码 134 终止，没有可读提示。
- **触发**：在只读目录启动，或用目录路径作为 `--db`。
- **根因**：`SaveManager` 构造在 `main` 的 `try` 之外。
- **修复**：`aec4d76` 把构造放进 `try` 并打印指引；`45b841d` 补齐对局内的异常边界与
  `cli_broken_db`。
- **回归**：`cli_broken_db`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 5 条。

### `#cli-db-non-ascii` 中文 --db 路径启动即崩溃

- **现象**：在中文 Windows 用户名/目录下用 `--db` 指定存档，进程以退出码 `-1073740791`
  终止，没有正常提示。
- **触发**：`einstein_cli --db "build\中文目录\存档.db"`。
- **根因**：`main` 接收的 `argv` 是系统 ANSI 代码页，直接交给 `std::filesystem::path`；
  `absolute()` 在 `try` 之外抛出 `filesystem_error: Cannot convert character sequence`。
- **修复**：`e264ad7`在 CLI 入口把 `argv` 从 ACP 转成 UTF-8，再用宽字符构造 `path`；
  `absolute()` 移入 `try`；SQLite 仍接收 UTF-8 路径。
- **回归**：`cli_args` 覆盖参数错误；中文路径需在中文 Windows 手工回归（CI 英文代码页
  无法稳定构造同一输入）。
- **来源**：`CODE_REVIEW3.md` M-1（2026-12-01，基线 `8174715`）。

### `#cli-eof-loop` stdin 关闭后菜单无限刷屏

- **现象**：管道输入结束或按 Ctrl+Z 后，主菜单提示反复打印，进程不退出。
- **触发**：`echo "" | ./einstein_cli`。
- **根因**：所有 `std::getline(std::cin, ...)` 的返回值被丢弃，读失败后循环继续。
- **修复**：`aec4d76` 引入 `read_line()` 返回 `bool`，各调用点读到结尾就退出；`3fa29e6` 补断言。
- **回归**：`cli_lifecycle`。
- **来源**：无（外部报告未覆盖）。

### `#cli-eof-after-ai` 终局前 stdin 结束会跳过结算展示

- **现象**：AI 落子形成终局后，程序仍在等“按回车继续”；此时 stdin 已结束，进程直接返回，
  终局棋盘与获胜方都不打印，玩家看到的是半局。
- **触发**：脚本或管道在 AI 回合结束后不再提供输入，且 AI 这一手形成了终局。
- **根因**：AI 回合结束后无条件等待回车，EOF 时走 `return`，绕过了循环外的结算展示。
- **修复**：`5ec8bf1` 在 AI 走子后先判 `phase == GameOver` 并 `break`，把结算交给循环外的统一展示。
- **回归**：`cli_eof_after_ai`。
- **来源**：代码审查（2026-11-27，基线 `f3942aa`）低 2 条。

### `#pair-block-shard-key` 分片组号重复把配对块并成一块

- **现象**：`--report` 合并多个分片的 CSV 后，`配对块:` 一行的块数远少于实际块数——10 个
  200 局分片合并出 100 块而不是 1000 块，块级 bootstrap 的独立单元由此失真。
- **触发**：分片跑（每片用自己的 `--seed`，组号都从 0 开始）后用 `--report` 合并。
- **根因**：汇总按 `row.group` 分块，组号只在分片内唯一；不同分片的同号组被当成同一块，
  组内的两局也不再是同一对局的两面。
- **修复**：`b3b3a43` 把块键取为 `(ai_seed, group)`，并在 `Summary::blocks` 与
  `docs/MATCH.md` 写明分片种子约定。
- **回归**：`match_cli` 的 `shards` 用例：两个分片各 2 局，合并后必须是 4 局、2 块。
- **来源**：外部评审（2026-12-03，基线 `b04de44`）。

### `#weights-silently-ignored` 不存在的权重文件被静默忽略

- **现象**：`--weights-a nope.bin` 照常跑完 200 局并以 0 退出，报告里看不出权重从未加载。
- **触发**：给不存在的权重路径，而评估不是 n-tuple（默认竞速评估根本用不到权重）。
- **根因**：权重校验读的是 `config.weights_path`，此时它还没有从选项里赋值；而且只在
  `eval == Ntuple` 时才检查文件是否存在，"给了权重却用别的评估"这条不一致没有报错。
- **修复**：`52be292` 让 `check_weights` 直接接收选项里的文本，并拒绝"给了权重文件但评估
  不是 n-tuple"。
- **回归**：`match_cli` 的 `bad-weights` 用例。
- **来源**：外部评审（2026-12-03，基线 `b04de44`）。

### `#cli-help-unreachable` `-h` 走不到、`--` 无法终止选项

- **现象**：`-h` 被当作未知选项；`--` 之后仍继续解析选项，无法传以 `-` 开头的路径。
- **根因**：`-h` 只认全名 `--help`；扫描器不识别终止符。
- **修复**：`42db5fb` 把 `-h` 归一化成 `--help`，`--` 之后一律按位置参数。
- **回归**：`parse_args_test` 的“`-h` 视为 `--help`”“`--` 之后一律按位置参数”。
- **来源**：`CODE_REVIEW_GLM.md` T-1（2026-12-10）。

## Botzone

### `#botzone-invalid-piece` 非法棋子编号被当作真实棋子

- **现象**：棋盘上出现 7 号、0 号或同方重复编号时，程序照常决策并返回空响应，直接判负。
- **触发**：请求里把某格写成 7，或把两个格子都写成 1。
- **根因**：`decode_board` 只检查 5×5 形状，不检查编号范围与同方唯一。
- **修复**：`9a50f5f` 增加范围与重复校验并按协议错误拒绝；`6f6a931` 补齐 `color`/`phase`
  组合校验。
- **回归**：`botzone_protocol`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 7 条。

### `#botzone-int-truncation` 超大整数被静默截断

- **现象**：`dice=4294967297` 被当成 1、`color=4294967296` 被当成红方、格子 `4294967297`
  被当成红 1，程序按与请求不同的局面决策。
- **触发**：请求里用超过 32 位范围的整数。
- **根因**：`json::get<int>()` 对宽整数静默窄化。
- **修复**：`73f3d86` 增加 `checked_json_int()`，先按 64 位读取再检查范围。
- **回归**：`botzone_protocol`。
- **来源**：外部审查（基线 `32853af`）第 1 条。

### `#botzone-input-unbounded` 平台输入没有上限

- **现象**：单行长度、JSON 嵌套层数、历史条数都不设限；每个回合把 `requests` 整表深拷贝。
- **触发**：平台返回超长行、超深嵌套或超长历史。
- **根因**：解析层直接信任输入，边解析边整表复制。
- **修复**：`42db5fb` 加 1 MiB 行上限、1 MiB 帧上限、64 层嵌套上限、最近 1024 条历史上限。
- **回归**：`botzone_protocol_test` 的“超长输入行被拒绝”“过深嵌套的输入行被拒绝”
  “超长历史被拒绝”。
- **来源**：`CODE_REVIEW_KIMI.md` P1-03、`CODE_REVIEW_GEMINI.md` P0-3（2026-12-10）。

## AI

### `#ai-shared-rng` 随机源不可复现且跨线程共享

- **现象**：相同的固定种子无法复现同一布阵；多线程同时调用时随机序列互相干扰。
- **触发**：用 `--seed` 启动两次，对比 AI 布阵。
- **根因**：`decide_layout()` 与 `decide_move()` 各有一个函数内 `static std::mt19937`，
  种子来自 `random_device`。
- **修复**：`aec4d76` 使用 `thread_local` 引擎加 `ai::set_random_seed()`。
- **回归**：`ai_level`。
- **来源**：外部报告（2026-11-15，基线 `f2e8bf5`）第 10 条。

### `#win-rate-truncated` 竞速表的概率行和小于 1

- **现象**：`estimate_win_rate()` 在远离终点的局面上可能返回略大于 1 或小于 0 的值；界面不展示
  该值，只有直接调用方会看到。
- **触发**：双方棋子离各自目标都很远，竞速表在 `kRaceMaxStep` 处截断。
- **根因**：建表时每行只累计截断内的到达概率，行和可能小于 1，`win_rate()` 直接拿它比较。
- **修复**：`52b08f7` 在建表时按行归一化，并在 `win_rate()` 里把结果夹到 `[0, 1]`。
- **回归**：`ai_search`。
- **来源**：代码审查（2026-11-27，基线 `f3942aa`）第 11 条。

### `#ntuple-train-depth-ignored` 训练器 --depth 解析后没有生效

- **现象**：`einstein_train_ntuple --depth 1` 与 `--depth 8` 生成的权重文件 SHA-256 完全相同；
  只改深度不会改变训练轨迹。
- **触发**：固定 seed、局数、epoch 与输出路径，只改 `--depth`。
- **根因**：`tools/ntuple_train.cpp` 调用的是 `ai::decide_move(state, ai::Level::Search)`，
  实际使用 `SearchConfig{}.max_depth` 的默认值；解析出的 `options.depth` 没有传进搜索。
- **修复**：`20cef2c` 改为 `ai::decide_move(state, ai::SearchConfig{options.depth})`。
- **回归**：`ntuple_train_depth`，用 depth 1 与 depth 2 的权重 SHA-256 比较。
- **来源**：代码审查（2026-11-30，基线 `0bface3`）P1 第 1 条。

### `#ntuple-invalid-float` 非有限学习率写出 NaN 权重

- **现象**：`einstein_train_ntuple --lr nan` 正常退出并写出模型；加载端不报错，权重中含
  153 个非有限值。
- **触发**：`--lr nan`、`--epsilon nan`、`--l2 inf`。
- **根因**：`std::from_chars` 把 `nan`/`inf` 解析成非有限 double 后直接进入训练；
  `NtupleWeights::save`/`load` 不检查权重是否有限。
- **修复**：`e264ad7`在参数解析、`save`、`load` 三层检查 `std::isfinite`；非法参数退出 2，
  非有限权重拒绝保存，坏文件加载抛异常。
- **回归**：`ntuple_train_validation`、`ai_search` 的非有限权重保存断言。
- **来源**：`CODE_REVIEW2.md` CR-01（2026-12-01，基线 `8174715`）。

### `#ntuple-train-help-exit` 训练器 --help 被当成参数错误

- **现象**：`einstein_train_ntuple --help` 打印帮助后退出 1；无参数也退出 1。
- **触发**：`einstein_train_ntuple --help`。
- **根因**：帮助分支返回 `std::nullopt`，`main` 统一按“参数错误”返回 1。
- **修复**：`e264ad7`区分“请求帮助”和“参数错误”：`--help` 返回 0，无参数/非法参数返回 2。
- **回归**：`ntuple_train_validation`。
- **来源**：`CODE_REVIEW2.md` CR-02（2026-12-01，基线 `8174715`）。

### `#rng-restore-discard` 读档用 discard 与掷骰分布不等价

- **现象**：读档后的下一掷偶尔与存档时不同；概率极低，靠常规回归几乎抓不到。
- **触发**：某次 `uniform_int_distribution` 发生拒绝采样，消耗两个引擎输出。
- **根因**：`restore_rng_state` 用 `gen_.discard(roll_count_)` 跳过输出，而 `roll_dice`
  每次可能消耗 1 或 2 个输出，二者不等价。
- **修复**：`e264ad7`抽出 `Game::draw_dice()`，`restore_rng_state` 按 `rolls` 次重放
  `draw_dice()`，不再用 `discard`。
- **回归**：`game_seed` 的读档续局断言；拒绝采样本身无法稳定构造，代码层保证等价。
- **来源**：`CODE_REVIEW3.md` L-01（2026-12-01，基线 `8174715`）。

### `#enum-underlying-type` 枚举越界转换是未定义行为

- **现象**：损坏存档的档位/阶段先 `static_cast` 成枚举再校验，形式上是 UB。
- **触发**：把 `ai_level`/`phase`/`side` 写成超出枚举值域的整数。
- **根因**：枚举没有固定底层类型，越界值转枚举不保证保留原值。
- **修复**：`e264ad7`给 `Side`/`Phase`/`Level`/`SearchKind`/`EvalKind` 加
  `: std::uint8_t`；先按整数范围校验，再转枚举。
- **回归**：`save_level` 的损坏/溢出断言、`ai_level` 的越界断言。
- **来源**：`CODE_REVIEW3.md` L-02（2026-12-01，基线 `8174715`）。

### `#ci-format-tools` CI 格式检查漏掉 tools

- **现象**：`tools/ntuple_train.cpp` 的格式问题不会被 CI 的 clang-format 检查发现。
- **触发**：只修改 `tools/` 并提交。
- **根因**：`.github/workflows/ci.yml` 的 `git ls-files` 只收集 `src tests benchmarks`。
- **修复**：`e264ad7`把 `tools` 加进格式检查文件集。
- **回归**：CI 格式检查本身；无 CTest。
- **来源**：`CODE_REVIEW2.md` CR-03（2026-12-01，基线 `8174715`）。

### `#ready-invariant-missing` 思考局面可以未就绪

- **现象**：`GameState` 在非布阵阶段把 `player1_ready`/`player2_ready` 留为 `false` 仍能通过
  `validate_state`；读档、Botzone 最小状态和测试夹具都可能构造这种局面。
- **触发**：手工构造思考阶段状态，或在 Botzone `move` 帧里只填棋盘、当前方和骰点。
- **根因**：校验只检查布阵阶段的就绪标志，没有要求非布阵阶段双方都已就绪。
- **修复**：`3cac8f8`在 `validate_state` 增加“非 LayOut 阶段双方必须就绪”，并修正
  `botzone_protocol` 与测试夹具。
- **回归**：`state_validation`、`game_state_guard`、`botzone_protocol`、`save_level`。
- **来源**：`CODE_REVIEW3.md` L-06（2026-12-01，基线 `8174715`）。

### `#gui-layout-snapshot` 布阵阶段快照消耗唯一告警

- **现象**：GUI 在布阵阶段刷新时触发一次预期内的快照拒绝，真正异常时不再显示告警。
- **触发**：进入布阵界面、触发一次重绘，再制造需要提示的异常。
- **根因**：`snapshot_scene()` 依赖底层忙状态拒绝，没有在入口显式判断 `LayOut`。
- **修复**：`3cac8f8`在 `GameWidget::snapshot_scene()` 开头对 `LayOut` 直接返回。
- **回归**：`gui_game_widget` 的布阵阶段快照断言。
- **来源**：`CODE_REVIEW3.md` L-07（2026-12-01，基线 `8174715`）。

### `#cli-dice-not-shown` 读档接续思考时不显示已掷骰点

- **现象**：从“电脑思考中”的存档续局，终端只提示输入，没有显示电脑已掷出的点数。
- **触发**：读档进入 `Player2Thinking` 且 `current_dice` 有值。
- **根因**：骰点提示只在人类掷骰分支打印，读档路径绕过了该分支。
- **修复**：`3cac8f8`在人类回合判断后补一次“你掷出了”提示，覆盖读档接续。
- **回归**：`cli_session`、`cli_lifecycle` 的思考阶段输出断言。
- **来源**：`CODE_REVIEW3.md` L-11（2026-12-01，基线 `8174715`）。

### `#cli-plus-sign` CLI 参数解析接受前导加号

- **现象**：`--seed +7`、`--games +20` 被接受，与文档只承诺十进制/`0x` 不一致；
  带空白的 `+ 7` 又被当成参数错误。
- **触发**：给整数参数加前导 `+`。
- **根因**：`parse_int_array` 用 `std::istringstream` 逐 token 读取，接受 `+` 和部分空白。
- **修复**：`3cac8f8`改用 `std::from_chars`，要求完整消费、拒绝前导 `+`、尾随字符与溢出。
- **回归**：`parse_integer` 的加号/尾随字符用例，以及 `menu_input` 的菜单编号用例。
- **来源**：`CODE_REVIEW3.md` L-13（2026-12-01，基线 `8174715`）。

### `#prepare-new-game-rng` 新局沿用上一局已消耗的随机流

- **现象**：同一个 `core::Game` 对象开始新局后，第一掷不是种子起点的骰序；
  `rng_state()` 的 `rolls` 仍保留上一局计数，与实际引擎状态不一致。
- **触发**：一局结束后调用 `prepare_new_game()` 再掷骰。
- **根因**：`prepare_new_game` 重置了 `GameState`，但没有清零 `roll_count_`，也没有把
  `gen_` 重新播种到 `seed_`。
- **修复**：`3cac8f8`在状态重置后清零 `roll_count_` 并 `gen_.seed(seed_)`。
- **回归**：`game_seed` 的“新局第一掷与同种子新局一致”。
- **来源**：`CODE_REVIEW1.md` P3-5（2026-12-01，基线 `8174715`）。

### `#benchmark-error-denominator` 异常局稀释基准胜率

- **现象**：`einstein_benchmark` 的胜率和平均手数固定除以 40；出现异常局时指标被低估。
- **触发**：对局循环因异常提前结束，`errors > 0`。
- **根因**：统计分母写死 `kGameCount`，没有按实际完成局数计算。
- **修复**：`3cac8f8`改用 `a_wins + b_wins + draws`，完成局数为 0 时输出 0。
- **回归**：`ai_benchmark` 的 40 局输出（正常路径）；异常路径由 runner 的 errors 计数覆盖。
- **来源**：`CODE_REVIEW1.md` P3-8（2026-12-01，基线 `8174715`）。

### `#baseline-contract-mismatch` 三个基线对空着法的处理不一致

- **现象**：没有可选着法时，贪婪与随机抛异常，防守返回默认着法，调用方无法统一处理；
  防守还漏了“吃光对方即胜”。
- **根因**：三个函数各自实现同一契约，没有对照。
- **修复**：`7ae5439` 统一抛 `std::invalid_argument`；贪婪与防守在吃光对手时直接获胜，
  不再依赖竞速表（它看不到这类终局）。
- **回归**：`ai_baseline_test` 的“没有合法着法时三个档位都抛异常”与“一步能进角时贪婪与
  防守都走进去”。
- **来源**：`CODE_REVIEW_CLAUDE.md` P1-3、`CODE_REVIEW_GLM.md` L-1/L-3（2026-12-10）。

### `#graph-float-boundary` 图搜索的胜率边界用 `float` 舍入

- **现象**：图搜索把边界胜率存成 `float`，与竞速表的 `double` 口径不一致，边界值被舍入。
- **根因**：结构体字段类型选宽了又选窄，没有统一到评估器的数值类型。
- **修复**：`d0d3c3d` 边界数组改 `std::array<double, 7>`，去掉两处 `static_cast<float>`。
- **回归**：`ai_search_test` 的图搜索档位用例（`max_nodes` 2000 下的胜率与着法）。
- **来源**：内部分析（2026-12-10，图搜索审查）。

### `#graph-dfs-starved` 图搜索的待展开集合是后进先出

- **现象**：深链局面下，节点预算被最深处的一条链吃光，宽度方向的兄弟节点根本没展开，
  返回的着法质量随预算抖动。
- **根因**：待展开集合用 `std::vector` 的 `back()`/`pop_back()`，语义是栈而不是队列。
- **修复**：`49a37ae` 改用 `std::queue<int>`（`push`/`front`/`pop`），先进先出。
- **回归**：`ai_search_test` 的图搜索档位用例；`COMMENTING.md` 第 18 条把“队列用
  `std::queue`”写成了强制规则。
- **来源**：`CODE_REVIEW_GPT.md`（2026-12-10）。

### `#mcts-uniform-expansion` MCTS 展开时忽略先验

- **现象**：未访问的子节点被均等地随机取一个，先验分布只在回传时起作用，展开顺序与评估
  无关。
- **根因**：`select_decision_child` 对 `visits == 0` 的子节点走 `uniform_int_distribution`。
- **修复**：`d0d3c3d` 改为按 PUCT 先验打分（`fpu + exploration * prior * sqrt(log_parent)`），
  先验为零的着法不再被均等抬举。
- **回归**：`ai_search_test` 的 MCTS 档位用例；先验对称时退化为均等，行为不变。
- **来源**：内部分析（2026-12-10）。

### `#config-validation-incomplete` 只校验期望搜索的参数

- **现象**：`playouts = 0`、`leaf_search_depth = 9`、`exploration = -1`、`max_nodes = 0`
  这类组合能通过校验，在运行时才炸。
- **根因**：`is_valid_player_config` 只看 `search == Expectiminimax` 那一支。
- **修复**：`d0d3c3d` 补 MCTS（`playouts >= 1`、`leaf_search_depth` 0~8、`exploration`
  为正有限数）与 Graph（`max_nodes >= 1`）校验。
- **回归**：`ai_level_test` 的 6 条非法组合断言。
- **来源**：`CODE_REVIEW_GLM.md` L-4、`CODE_REVIEW_KIMI.md` P2-02（2026-12-10）。

### `#ntuple-duplicate-cell` n-tuple 有一组与另一组重复、(4,0) 从未被覆盖

- **现象**：第 6 组 tuple 与第 1 组完全重复，`(4,0)` 这一格从未进入任何特征，评估器对这些
  局面系统性失明。
- **根因**：手工誊写 tuple 布局时复制粘贴，没有做覆盖检查。
- **修复**：`d0d3c3d` 把第 6 组末格改为 `(4,0)`，版本号升到 3，重训 `data/ntuple_einstein_v3.bin`
  （5000 局、150688 样本、验证准确率 58.7%）。
- **回归**：`ai_search_test` 的 n-tuple 评估器用例；权重文件随提交入库。
- **来源**：`CODE_REVIEW_GPT.md`（2026-12-10）。

