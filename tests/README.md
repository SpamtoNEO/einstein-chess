# 测试指南

[构建项目](../docs/BUILD.md) 后，在仓库根目录执行以下命令。把 `build` 换成实际构建目录。

```sh
ctest --test-dir build -N                           # 查看本次配置注册了哪些测试
ctest --test-dir build --output-on-failure          # 运行全部，失败时显示输出
ctest --test-dir build -L core --output-on-failure  # 只测核心规则和底层工具
ctest --test-dir build -R '^ai_search$' -V           # 查看一个用例的每条断言
```

## 从一条测试读起

打开 [AI 走棋测试](ai/ai_search_test.cpp)，找到 `check_immediate_win()`。红方 1 号在 (3,3)，骰点为 1。
测试让 AI 选择一步棋，预期落点是目标角 (4,4)，随后再检查这步棋是否合法。
这里的预期来自棋规。如果调用同一个 AI 生成预期答案，算法选错了也能通过。

同一个 `ai_search` 测试还会运行[竞速评估](ai/race_cases.cpp)、[权重读写](ai/ntuple_cases.cpp)
和[期望搜索](ai/expectiminimax_cases.cpp)。要单独验证搜索算法时，先关掉四子表，避免直接查表得出答案。
[残局表测试](ai/endgame_test.cpp)另外用棋规穷举到终局，并检查三种搜索从五子进入四子时的选步。

C++ 测试用 [expect 和 finish](support/test_support.h) 记录断言并返回退出码。
需要启动程序的场景由 CMake 脚本传入参数和输入，核对退出码、输出或生成的文件。
例如[命令行存读档](cli/cli_flow_test.cmake)比较直接续玩和重新启动读档两条路径的骰序。

## 失败时去哪里看

测试目录与 CTest 标签同名。跨组共用的断言、局面构造和临时目录放在 [support](support)，
只给一组使用的辅助代码和输入留在该组目录内。

| 标签 | 先看什么 | 示例 |
| --- | --- | --- |
| `core` | 合法着法、阶段切换、骰子序列 | [规则对照](core/core_rules_test.cpp) · [走子记录与重演](core/game_history_test.cpp) |
| `ai` | 走棋、档位、配对或训练 | [换边与播种](ai/ai_match_test.cpp) · [编号反转与权重读写](ai/ntuple_cases.cpp) |
| `storage` | 存档读写与非法数据 | [存档往返](storage/storage_roundtrip_test.cpp) · [走子重演和事务回滚](storage/save_history_test.cpp) · [损坏样本](storage/save_format_test.cpp) |
| `gui` | 点击位置、对话框、异步选步、状态显示与声音 | [棋盘边缘点击](gui/board_geometry_test.cpp) · [自定义对手](gui/gui_opponent_test.cpp) · [存档选择和覆盖](gui/gui_save_dialog_test.cpp) · [读档续玩和帮助](gui/gui_dialogs_test.cpp) · [电脑回合与取消](gui/gui_reconcile_test.cpp) · [离线混音](gui/gui_audio_test.cpp) |
| `cli` | 参数解析、交互、程序输出与报告 | [比赛报告](cli/match_cli_test.cmake) |
| `botzone` | 平台消息与响应 | [协议输入](botzone/botzone_protocol_test.cpp) · [程序入口](botzone/botzone_process_test.cmake) |

GUI 用例使用 Qt 的 `offscreen` 平台。关闭 GUI 构建时，CTest 会跳过这些用例。
检查截图时需加载程序使用的 Qt 资源和样式，离屏环境还要提供相同的字体。真实窗口的缩放和鼠标手感需要在桌面检查。棋力比较另见[配对比赛](../docs/MATCH.md)。

## 添加或合并用例

- 在[测试注册表](CMakeLists.txt)设置分组、名称和超时。写文件时使用独立目录，见
  [C++ 用例](support/test_directory.h)和 [CMake 脚本](support/test_directory.cmake)。
- 一个程序里有多个场景时，每个场景写成有名字的函数，由 `main()` 准备环境并依次调用。
  需要提前关闭数据库等资源时，保留局部作用域。
- 同一行为的不同输入放在一起。用手算局面、固定输入或[独立规则实现](core/reference_rules.cpp)判断结果。
  随机行为固定种子。只有指定走法确实是要求时才固定坐标。可调预算检查约束，避免写死预设数值。
- 合并测试时逐项核对断言，保留能复现旧问题的最小场景。历史原因写入[缺陷记录](../docs/HISTORY.md)。
