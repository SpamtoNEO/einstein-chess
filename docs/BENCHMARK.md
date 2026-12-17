# AI 性能基准

用 `einstein_benchmark` 测固定局面的每手延迟。要比较两个 AI 的胜负，请用[配对匹配赛](MATCH.md)。

## 测量环境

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

## 复现命令

benchmark 目标随正常构建编译，但不注册为 CTest 用例。为了避免 Debug 的 `-Og` 污染耗时数据，建议单独建 Release 目录：

```bash
cmake -S . -B build-bench -G "MinGW Makefiles" \
  -DCMAKE_BUILD_TYPE=Release \
  -DEINSTEIN_BUILD_GUI=OFF \
  -DEINSTEIN_BUILD_TESTS=OFF
cmake --build build-bench --target einstein_benchmark --parallel 8
./build-bench/bin/einstein_benchmark                       # 默认 depth 4、每局面 20 次
./build-bench/bin/einstein_benchmark --depth 6 --repeats 100   # 固定深度 6
```

`build-bench/` 是临时目录，不必提交；benchmark 源码在 `benchmarks/ai_benchmark.cpp`。选项：

| 参数        | 含义                                   | 默认 |
| ----------- | -------------------------------------- | ---- |
| `--depth D` | 最大搜索深度，0~10，有节点或时间预算时可用 `0` 表示不限深度 | 4 |
| `--min-depth D` | 迭代加深的起始深度，1~10，有深度上限时不能超过上限 | 1 |
| `--node-budget N` | 节点预算；`0` 表示不限节点 | 0 |
| `--repeats N` | 每个局面的采样次数，至少 5           | 20   |
| `--time-budget N` | 每手时间预算（毫秒），`0` 表示不限时 | 0 |
| `--help`    | 打印帮助并退出                         | 否   |

给定节点或时间预算时，搜索从 `--min-depth` 起逐层加深，整轮算到底就停止。
预算耗尽时优先采用最近一轮完整结果。每个局面行末打印 `nodes=<展开节点数> depth=<实际到达深度>`。

## 测量方法

### 每手延迟

对四种合法局面各测 `--repeats` 次（默认 20），先跑一次 warmup，再用 `std::chrono::steady_clock` 记录每次
`ai::decide_move(state, config)` 的墙钟耗时。基准显式设置深度并关闭四子表，方便和旧数据比较。
其中的残局用例仍测量搜索本身。

- **opening**：6v6 初始布阵，骰点 5，恰好选中 5 号，只有一枚可选子；
- **fallback**：双方去掉 5 号后掷出 5，4/6 两枚都可选，分支因子最大；
- **midgame**：双方各 4 子，骰点 3；
- **endgame**：双方各 2 子，骰点 2。

表中给出中位数与 p95。p95 用最近秩法计算，更接近“用户偶尔遇到的那次卡顿”，而不是只看平均值。

## 历史测量（深度 4，单位为 ms）

| 局面     | 中位数 | p95（次大值） | 最小值 | 最大值 |
| -------- | -----: | ------------: | -----: | -----: |
| opening  |   8.34 |          8.79 |   6.22 |   9.01 |
| fallback |   9.08 |         10.04 |   8.62 |  10.46 |
| midgame  |   2.04 |          2.60 |   1.92 |   2.72 |
| endgame  |   0.19 |          0.45 |   0.18 |   0.45 |

每个局面只有 20 次采样，按最近秩法计算的 p95 就是次大值。评估时间预算时建议单进程运行，
用 `--repeats 100` 或更多样本重测，留意最大耗时。

## 解读

固定深度的结果不能直接推算限时搜索的耗时。用 `--time-budget` 配合 `--min-depth`、`--depth`
可以模拟 Botzone 的搜索预算。基准关闭四子表，每次采样都从空置换表开始，未计入进程启动和平台调度。
要看连续走棋时的搜索复用和整手响应时间，见[实验台账](EXPERIMENTS.md)第 3.20 节。
每行的节点数与到达深度来自计时后另跑的一次搜索，限时模式下可能与某次采样不同。

## 局限

- 局面是人工构造的代表性状态，不是从真实对局中采样；不覆盖所有分支形态。
- 不含布阵阶段、JSON 解析、GUI 事件循环和数据库 I/O；这些开销在 Botzone/GUI 实测中另算。
- 只测一台 Windows 机器和 GCC 16.2.0；不能代表其他平台或编译器。

## 相关文档

- [AI 棋力匹配](MATCH.md)
- [使用说明](USAGE.md)
- [设计取舍与边界](DESIGN.md)
- [构建与测试](BUILD.md)
