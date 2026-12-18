# Botzone 协议与适配层

`einstein_botzone` 使用 JSON 交互和[长时运行](https://wiki.botzone.org.cn/index.php?title=Bot#长时运行)。
程序跨回合保留四子表和本局的搜索缓存，每手根据最新请求重建局面，不读写玩家存档。

## 构建和提交

[单独构建 Botzone](BUILD.md#无-gui-构建) 会生成程序和 `data/endgame4.bin`。
Windows 和 Linux 从可执行文件旁读取这张表，可以在其他目录启动程序。其他本地平台从工作目录读取。

在 Botzone 的用户存储空间中，将表上传到 `data/endgame4.bin`。
平台编译时会定义 `_BOTZONE_ONLINE`，程序从运行目录下的 `data/` 读取。
提交 C++17 源码时选择 JSON 交互，勾选「允许长时运行 / 给出输入后不 EOF」。
这一设置会影响同一个 Bot 的所有版本。

本地 CMake 目标按多个源文件编译。提交用的单文件需要另行合并，并按平台编译日志中的选项编译、链接。仅在新版 GCC 上定义
`_BOTZONE_ONLINE` 无法验证旧标准库的兼容性。面向 GCC 7 打包时，单文件版需要用普通文件流直接打开
`data/endgame4.bin`，保留完整校验，合并时排除未用的搜索和评估实现，避免依赖
`<filesystem>` 和 `<memory_resource>`。

## 一个进程如何走多手

1. 首次启动时，平台发来一行 JSON。程序加载并校验四子表，分配置换表，再处理 `requests` 数组的最后一条请求。
2. 每回合向标准输出写一行 JSON 响应，另起一行写 `>>>BOTZONE_REQUEST_KEEP_RUNNING<<<`，刷新输出。
3. 后续回合平台只发当前请求。每条消息以换行结束，程序收到 EOF 时退出。

收到布阵请求或完整的 `requests` 历史时，旧搜索结果失效。只读的四子表继续使用。

例如，下面两行分别是布阵请求和一次走子请求。第二行省略了历史，程序直接读取顶层的 `phase`。

```jsonl
{"requests":[{"phase":"layout","color":1}],"responses":[]}
{"phase":"move","color":1,"dice":4,"board":[[0,0,0,0,0],[0,0,2,0,0],[0,0,0,0,0],[0,0,6,-6,0],[0,0,0,0,0]]}
```

对应的标准输出如下。走子示例中蓝方只剩 6 号，骰点 4 降级到 6 号，从 (3,3) 走到 (2,2)。

```text
{"response":{"layout":[1,2,5,6,3,4]}}
>>>BOTZONE_REQUEST_KEEP_RUNNING<<<
{"response":{"x0":3,"x1":2,"y0":3,"y1":2}}
>>>BOTZONE_REQUEST_KEEP_RUNNING<<<
```

## 请求与响应

| 字段 | 约定 |
| --- | --- |
| `requests` | 若提供，必须是对象数组。只取最后一条，忽略 `responses`。空数组按布阵处理。没有该字段时直接读取顶层请求，顶层也没有 `phase` 时按布阵处理 |
| `phase` | `layout` 返回[默认布阵](../src/ai/ai.h)，`move` 返回走子坐标。未知字符串或历史末条缺少阶段会返回空响应，仍发送续运行标志 |
| `color` | 走子时必填，0 为红方，1 为蓝方。布阵不依赖颜色，双方按各自的 `region` 顺序落子 |
| `dice` | 当前骰点，取 1～6 的整数 |
| `board` | 5×5 整数矩阵。正数为红子编号，负数为蓝子编号，0 为空格。同方编号不能重复 |
| `response.layout` | 棋子编号 1～6 的排列 |
| `response.x0`、`y0`、`x1`、`y1` | 起点和终点的行、列，均从 0 开始 |

[协议层](../src/ui/botzone/botzone_protocol.cpp)在转换整数前检查范围，防止截断后得到错误的编号。
走子前还会调用 `core::validate_state()` 检查整个局面，例如已经占角的棋局不能继续走子。

## 异常与计时

输入超限、JSON 语法错误、`phase` 类型错误、走子字段非法、局面无效或四子表加载失败，均按协议错误处理。
[入口](../src/ui/botzone/main_botzone.cpp)把协议错误和内部异常分开写到标准错误。
发生异常时，标准输出只返回一行 `{"response":{}}`，随后退出，不发送续运行标志，也不改用无表搜索。

[平台配置](../src/ai/ai.h)只给搜索设置时间预算，不限深度。整轮算到底就停止加深。
首次请求通常是布阵，下一回合走子可用完整预算。
若进程重启后第一条请求就要走子，程序从这一手的预算中扣除读表和分配缓存的时间。
机器负载会改变完成的深度，并列着法也可能因随机种子不同而变化。
[实验台账](EXPERIMENTS.md)第 3.16～3.17 节记录平台计时、预算和深度选择，第 3.20～3.22 节记录跨手复用、单文件兼容性和根走法顺序的复核。

## 本地验证

```sh
ctest --test-dir build -L botzone --output-on-failure
echo '{"requests":[],"responses":[]}' | ./build/bin/einstein_botzone
```

[协议测试](../tests/botzone/botzone_protocol_test.cpp)核对字段与走法，[进程测试](../tests/botzone/botzone_process_test.cmake)
检查连续收发、重启、异常退出和读表失败。核对已提交的版本时，以当时上传的源码和数据文件为准。
