# AI 性能基准

`einstein_benchmark` 用于在四类代表性固定局面上测量期望搜索的**单步墙钟延迟**；若需比较两套 AI 配置的相对胜率，请使用[AI 棋力匹配赛](MATCH.md)。

## 历史测量环境

下文历史延迟数据采集自以下软硬件基线：

| 项目 | 配置 |
| --- | --- |
| CPU | Intel Core i9-14900HX（24 物理核 / 32 线程） |
| 内存 | 31.7 GB |
| 操作系统 | Windows 11 家庭版 中文版 10.0.26200 |
| 编译器 | GCC 16.2.0（MSYS2 UCRT64） |
| CMake | 4.4.3 |
| 生成器 | MinGW Makefiles |
| 构建类型 | Release（显式 `-O2`） |
| 构建选项 | `-DEINSTEIN_BUILD_GUI=OFF -DEINSTEIN_BUILD_TESTS=OFF` |

## 在当前版本测量

基准程序随默认构建一并编译；CTest 仅核验其命令行参数解析与小预算下的输出契约，不对真实耗时设限。做正式性能对比时，建议建立独立 Release 目录，并显式固定与历史基线一致的 GCC `-O2` 标志，避免把编译器优化级别变动误判为算法提速：

```bash
cmake -S . -B build/bench -G "MinGW Makefiles" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" \
  -DEINSTEIN_BUILD_GUI=OFF \
  -DEINSTEIN_BUILD_TESTS=OFF
cmake --build build/bench --target einstein_benchmark --parallel 8
./build/bench/bin/einstein_benchmark                          # 默认 depth=4，每局面 20 次
./build/bench/bin/einstein_benchmark --depth 6 --repeats 100  # 固定深度 6，每局面 100 次
```

以上命令面向 Windows MSYS2 终端；其他平台可省略 `-G "MinGW Makefiles"`。完整参数约束见 [ai_benchmark.cpp](../benchmarks/ai_benchmark.cpp)：

| 参数 | 含义 | 默认值 |
| --- | --- | --- |
| `--depth D` | 最大搜索深度（`0`～`10`）；搭配节点或时间预算时可填 `0` 表示不设上限 | `4` |
| `--min-depth D` | 迭代加深的起始深度（`1`～`10`）；有正的深度上限时不得超过上限 | `1` |
| `--node-budget N` | 节点预算；`0` 表示不限节点 | `0` |
| `--repeats N` | 每个测试局面的采样次数（至少 `5`） | `20` |
| `--time-budget N` | 每手墙钟时间预算（毫秒）；`0` 表示不限时 | `0` |
| `--help` | 打印参数说明与预算上限并退出 | 否 |

当传入正的 `--node-budget` 或 `--time-budget` 时，搜索从 `--min-depth` 起逐层加深，整轮所有分支算到底即提前停手；预算耗尽时优先返回最近一轮完整搜完的最佳着法。

关于输出指标的口径：

- `nodes` 统计本次决策进入搜索的总节点数（含被中断的最后一轮）。
- `depth` 表示**完整搜完**的最深层数；若只有唯一合法着法，或连起始深度都未能完成，则记为 `0`。
- 上述两项统计来自计时采样结束后额外执行的一次决策，因此在限时模式下可能与某一次具体采样略有出入。

## 测量方法

基准对四个手工构造的合法局面各执行 `--repeats` 次采样：先运行一次预热（warmup），随后以 `std::chrono::steady_clock` 逐次记录 `ai::decide_move(state, config)` 的墙钟耗时。为保持与旧版数据的纵向可比性，基准显式设定深度并**关闭四子残局表**——即便在残局用例中，测量的依然是纯粹搜索开销。

- **`opening`**：6v6 初始布阵，掷出 `5` 点且 5 号在场，仅一枚棋子可选；
- **`fallback`**：双方移去 5 号后掷出 `5` 点，4 号与 6 号双候选，分支因子最大；
- **`midgame`**：双方各余 4 子，掷出 `3` 点；
- **`endgame`**：双方各余 2 子，掷出 `2` 点。

中位数与 p95 均采用最近秩法统计（例如 20 次采样排序后，第 10 项为中位数，第 19 项为 p95）。

## 历史测量基线（深度 4，单位：ms）

| 局面 | 中位数 | p95（次大值） | 最小值 | 最大值 |
| --- | ---: | ---: | ---: | ---: |
| `opening` | 8.34 | 8.79 | 6.22 | 9.01 |
| `fallback` | 9.08 | 10.04 | 8.62 | 10.46 |
| `midgame` | 2.04 | 2.60 | 1.92 | 2.72 |
| `endgame` | 0.19 | 0.45 | 0.18 | 0.45 |

> 上表仅反映历史采集时的实现水平。若要据此评估线上限时预算，请在空闲环境下单进程运行、将 `--repeats` 提高至 `100` 及以上，并重点关注最大尾延迟。

## 结果解读

- **固定深度与限时预算不可混算**：仅传 `--time-budget` 而不调整 `--depth` 时，搜索仍会在默认的深度 4 提前停下；若要贴近 [Botzone 线上预算](../src/ai/ai.h)，请使用 `--depth 0 --min-depth 4 --time-budget 800`。
- **隔离单手搜索与跨手复用**：本基准关闭四子表，且每次采样均从空置换表起步，不包含进程启动与平台调度耗时。若需观察实战连续行棋时的跨手缓存复用与整手端到端耗时，请查阅[实验台账](EXPERIMENTS.md)第 3.20 节。

## 已知局限

- 四个测试局面均为人工构造的典型横截面，不代表真实对局的完整状态分布。
- 计时只覆盖 `ai::decide_move()` 本体，不含布阵、JSON 编解码、GUI 事件循环与 SQLite 读写开销。
- 历史数据仅采集于单台 Windows 机器与 GCC 16.2.0，不可直接外推至其他硬件架构、操作系统或编译器。

## 相关文档

- [AI 棋力匹配赛](MATCH.md)
- [使用说明](USAGE.md)
- [设计取舍](DESIGN.md)
- [构建与测试](BUILD.md)
