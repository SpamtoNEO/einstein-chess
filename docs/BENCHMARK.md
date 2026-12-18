# AI 性能基准

用 `einstein_benchmark` 测固定局面的每手延迟。要比较两个 AI 的胜负，请用[配对比赛](MATCH.md)。

## 历史测量环境

| 项目     | 值                                                    |
| -------- | ----------------------------------------------------- |
| CPU      | Intel Core i9-14900HX，24 物理核 / 32 线程            |
| 内存     | 31.7 GB                                               |
| 操作系统 | Windows 11 家庭版 中文版 10.0.26200                   |
| 编译器   | GCC 16.2.0（MSYS2 UCRT64）                            |
| CMake    | 4.4.3                                                 |
| 生成器   | MinGW Makefiles                                       |
| 构建类型 | Release（`-O2`）                                      |
| 构建选项 | `-DEINSTEIN_BUILD_GUI=OFF -DEINSTEIN_BUILD_TESTS=OFF` |

## 在当前版本测量

基准程序随默认构建编译。CTest 只检查命令行参数和小预算下的输出，不设耗时门槛。
正式测量建议单独建 Release 目录。下面的命令显式使用历史测量时的 GCC 优化级别，
以免把编译选项的变化算成算法收益。

```bash
cmake -S . -B build/bench -G "MinGW Makefiles" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" \
  -DEINSTEIN_BUILD_GUI=OFF \
  -DEINSTEIN_BUILD_TESTS=OFF
cmake --build build/bench --target einstein_benchmark --parallel 8
./build/bench/bin/einstein_benchmark                       # 默认 depth 4、每局面 20 次
./build/bench/bin/einstein_benchmark --depth 6 --repeats 100   # 固定深度 6
```

以上命令在 Windows 的 MSYS2 终端中执行。其他环境可省略 `-G "MinGW Makefiles"`。参数取值见[基准程序](../benchmarks/ai_benchmark.cpp)。

| 参数        | 含义                                   | 默认 |
| ----------- | -------------------------------------- | ---- |
| `--depth D` | 最大搜索深度，0~10，有节点或时间预算时可用 `0` 表示不限深度 | 4 |
| `--min-depth D` | 迭代加深的起始深度，1~10，有深度上限时不能超过上限 | 1 |
| `--node-budget N` | 节点预算；`0` 表示不限节点 | 0 |
| `--repeats N` | 每个局面的采样次数，至少 5           | 20   |
| `--time-budget N` | 每手时间预算（毫秒），`0` 表示不限时 | 0 |
| `--help`    | 打印帮助并退出                         | 否   |

指定正的 `--depth` 时，`--min-depth` 不能超过它。节点和时间预算的上限见 `--help`。
给定节点或时间预算时，搜索从 `--min-depth` 起逐层加深，整轮算到底就停止。
预算耗尽时优先采用最近一轮完整结果。输出中的 `nodes` 是进入搜索的节点数，包含被中断的一轮。
`depth` 是**完整搜完**的最深层数。只有一手可走或起始深度都没算完时，`depth` 为 0。
这两个数字来自计时结束后额外运行的一次搜索，限时模式下可能与某次采样不同。

## 测量方法

### 每手延迟

对四种合法局面各测 `--repeats` 次（默认 20），先跑一次 warmup，再用 `std::chrono::steady_clock` 记录每次
`ai::decide_move(state, config)` 的墙钟耗时。基准显式设置深度并关闭四子表，方便和旧数据比较。
其中的残局用例仍测量搜索本身。

- **opening**：6v6 初始布阵，骰点 5，恰好选中 5 号，只有一枚可选子；
- **fallback**：双方去掉 5 号后掷出 5，4/6 两枚都可选，分支因子最大；
- **midgame**：双方各 4 子，骰点 3；
- **endgame**：双方各 2 子，骰点 2。

中位数和 p95 都按最近秩法取样。20 次测量中，排序后的第 10 个值是中位数，第 19 个值是 p95。

## 历史测量（深度 4，单位为 ms）

| 局面     | 中位数 | p95（次大值） | 最小值 | 最大值 |
| -------- | -----: | ------------: | -----: | -----: |
| opening  |   8.34 |          8.79 |   6.22 |   9.01 |
| fallback |   9.08 |         10.04 |   8.62 |  10.46 |
| midgame  |   2.04 |          2.60 |   1.92 |   2.72 |
| endgame  |   0.19 |          0.45 |   0.18 |   0.45 |

以上结果只代表当时的实现。评估时间预算时建议单进程运行，用 `--repeats 100` 或更多样本重测，留意最大耗时。

## 解读

固定深度的结果不能直接推算限时搜索的耗时。只传 `--time-budget` 仍会在默认深度停下。
要模拟[Botzone 的预算](../src/ai/ai.h)，可用 `--depth 0 --min-depth 4 --time-budget 800`。
基准关闭四子表，每次采样都从空置换表开始，未计入进程启动和平台调度。
要看连续走棋时的搜索复用和整手响应时间，见[实验台账](EXPERIMENTS.md)第 3.20 节。

## 局限

- 局面是人工构造的代表性状态，不是从真实对局中采样；不覆盖所有分支形态。
- 不含布阵阶段、JSON 解析、GUI 事件循环和数据库 I/O；这些开销在 Botzone/GUI 实测中另算。
- 只测一台 Windows 机器和 GCC 16.2.0；不能代表其他平台或编译器。

## 相关文档

- [AI 棋力匹配](MATCH.md)
- [使用说明](USAGE.md)
- [设计取舍与边界](DESIGN.md)
- [构建与测试](BUILD.md)
