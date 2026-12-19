# 测试指南

完成[项目构建](../docs/BUILD.md)后，可在仓库根目录直接通过 CTest 运行回归套件（按实际构建目录替换命令中的 `build`）：

```sh
ctest --test-dir build -N                           # 列出当前构建配置下注册的全部测试
ctest --test-dir build --output-on-failure          # 运行全套测试，仅在失败时打印详细输出
ctest --test-dir build -L core --output-on-failure  # 仅运行指定标签组（如 core）
ctest --test-dir build -R '^ai_search$' -V          # 按名称精确定位单个用例并逐条查看断言
```

## 从一条测试读起

想快速摸清本仓库的测试写法，建议直接打开 [ai_search_test.cpp](ai/ai_search_test.cpp) 并找到 `check_immediate_win()`：红方 1 号位于 `(3,3)`、骰点为 `1`，测试调用 AI 决策，断言其落点必然是目标角 `(4,4)`，再额外校验该着法符合棋规。关键在于**预期答案独立源自棋规**——若拿被测 AI 自身生成预期结果，算法算错也会自圆其说地通过。

同一个 `ai_search` 可执行测试串联了[竞速评估](ai/race_cases.cpp)、[n-tuple 权重读写](ai/ntuple_cases.cpp)与[期望搜索](ai/expectiminimax_cases.cpp)三组场景。单独验证搜索算法本身时，测试用例会显式关闭四子残局表，防止算法直接查表绕过搜索逻辑；而[残局表测试](ai/endgame_test.cpp)则另写了一套纯粹依据棋规穷举到终局的独立求解器，用来校核四子表精度，并覆盖三种搜索从五子局面切入四子表时的选步行为。

按测试形态分为两类：

- **C++ 单元与组件测试**：统一通过 [expect 与 finish](support/test_support.h) 汇总断言结果并返回进程退出码。
- **CMake 端到端进程测试**：针对命令行参数、标准输入输出、退出码与落盘文件，由 `.cmake` 脚本拉起真实可执行文件逐项核对（例如[命令行存读档测试](cli/cli_flow_test.cmake)会直接比对“连续下完”与“存档重启读回”两条路径的骰点序列是否丝毫不差）。

## 失败时去哪里排查

测试子目录名称与 CTest 标签一一对应。跨组复用的断言宏、局面构造夹具与隔离临时目录沉淀在 [support/](support)；仅服务于单一测试组的辅助代码与固定输入文本则留在各自目录内。

| CTest 标签 | 核心覆盖范围 | 典型用例入口 |
| --- | --- | --- |
| `core` | 合法着法、状态机流转、随机流与骰序 | [规则对照](core/core_rules_test.cpp) · [走子记录与重演](core/game_history_test.cpp) |
| `ai` | 搜索选步、预设档位、换边配对与离线训练 | [换边与播种](ai/ai_match_test.cpp) · [编号反转与权重读写](ai/ntuple_cases.cpp) |
| `storage` | SQLite 存档读写、事务回滚与畸形数据拦截 | [存档往返](storage/storage_roundtrip_test.cpp) · [走子重演与事务回滚](storage/save_history_test.cpp) · [损坏样本](storage/save_format_test.cpp) |
| `gui` | 几何命中、弹窗交互、异步选步、状态文案与音频混音 | [棋盘边缘点击](gui/board_geometry_test.cpp) · [自定义对手](gui/gui_opponent_test.cpp) · [存档选择与覆盖](gui/gui_save_dialog_test.cpp) · [读档续玩与帮助](gui/gui_dialogs_test.cpp) · [电脑回合与取消](gui/gui_reconcile_test.cpp) · [离线混音](gui/gui_audio_test.cpp) |
| `cli` | 参数切词、终端交互、错误退出码与合并报告 | [比赛报告校验](cli/match_cli_test.cmake) |
| `botzone` | 平台 JSON 协议校验与长时运行进程行为 | [协议输入校验](botzone/botzone_protocol_test.cpp) · [长时进程入口](botzone/botzone_process_test.cmake) |

### 离屏 GUI 测试边界

全部 `gui` 用例均在 Qt `offscreen` 平台插件下无头运行；当以 `-DEINSTEIN_BUILD_GUI=OFF` 构建时，CTest 自动跳过这组用例。需要注意的是，若要对离屏渲染做截图级检查，必须完整加载程序自身的 Qt 资源与样式表，且环境需提供一致的字体；真实桌面窗口的缩放表现与鼠标拖拽手感，仍需在实机界面中人工复核。AI 相对棋力的量化评估则交由[配对比赛](../docs/MATCH.md)承担。

## 新增与合并用例原则

- **注册与目录隔离**：在[测试注册表](CMakeLists.txt)中明确声明标签组、用例名与超时上限。凡涉及磁盘写入的测试，一律申请独立临时目录（见 [C++ 临时目录辅助](support/test_directory.h)与 [CMake 临时目录脚本](support/test_directory.cmake)），避免手工直跑测试时误覆盖工作区文件。
- **场景组织**：单个测试可执行程序包含多个场景时，每个场景拆分为具名函数，由 `main()` 统一准备环境并依次调用；若某场景需要提前释放 SQLite 连接等句柄，保留显式局部作用域即可。
- **独立真值与确定性**：同一行为的不同边界输入归并到一起验证；预期结果优先取自手算盘面、固定输入或[独立参考规则实现](core/reference_rules.cpp)。涉及随机性的路径固定种子；仅当棋规要求唯一着法时才硬编码精确坐标；面对可调预算的搜索算法，测试其通用约束而非写死当前预设数字。
- **审慎合并**：整理或合并旧用例时须逐条核对断言，完整保留能够复现历史缺陷的最小场景，并将来龙去脉沉淀至[缺陷台账](../docs/HISTORY.md)。
