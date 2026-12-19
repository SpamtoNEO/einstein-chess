# 构建与测试

下文所有命令均在仓库根目录执行。构建需要 **CMake ≥ 3.20**、**C 编译器**（用于内置的 SQLite 与 miniaudio）、**支持 C++17 的 C++ 编译器**以及对应的构建驱动（Ninja / Make 等）；默认完整构建还依赖 **Qt 6 Widgets**。

SQLite、nlohmann/json 与 miniaudio 源码均已内置在 `third_party/` 下。图形界面将[美术与音频素材](../THIRD_PARTY_NOTICES.md#素材来源)直接编入 Qt 资源系统，既不需要安装 Qt Multimedia，也无需手工拷贝图片或音频文件。

## 从零构建

以下命令面向单配置生成器。本项目主力验证环境为 **Windows + MSYS2 UCRT64（GCC + Qt 6）**；如需显式指定生成器，首次配置时附加 `-G "MinGW Makefiles"` 即可：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

- **产物位置**：单配置构建的可执行文件统一输出至 `build/bin/`。若使用 Visual Studio 等多配置生成器，编译时加 `--config Release`、测试时加 `-C Release`，产物位于 `build/bin/Release/`。请按本机 CPU 核心数与内存大小调整 `--parallel` 并行度。
- **优化级别**：默认沿用所选工具链与构建类型的编译选项；若要严格复测历史单步耗时，请使用[基准构建命令](BENCHMARK.md#在当前版本测量)显式固定 GCC `-O2`。

## 按需构建单个目标

日常开发推荐完整构建以便跑通全套回归测试；若仅准备课程演示或评测，完成配置后指定单个 `--target` 即可加速编译：

```sh
cmake --build build --target einstein_gui --parallel 8
```

| 目标名 | 用途说明 |
| --- | --- |
| `einstein_gui` | Qt 6 图形界面对弈与课程展示 |
| `einstein_cli` | 终端交互对局与复现 GUI 现场快照 |
| `einstein_botzone` | 本地验证 Botzone 平台请求与长时运行响应 |
| `einstein_benchmark`、`einstein_match` | 固定局面单步耗时基准与 AI 换边配对赛 |
| `einstein_train_ntuple` | n-tuple 评估权重离线训练器 |
| `einstein_endgame_table` | 单独构建并生成四子残局表 |

### 四子残局表与跨机携带

编译 `einstein_gui`、`einstein_cli`、`einstein_botzone` 或 `einstein_match` 时，CMake 会自动调用[残局表生成器](../tools/endgame_build.cpp)，在可执行文件旁生成 `data/endgame4.bin`（约 **52 MiB**）。表文件缺失或生成器重新构建后，CMake 会重新生成该表。若运行时校验失败，删去损坏的 `endgame4.bin` 后重新构建即可。生成的二进制表不入 Git。

跨机演示时请注意三件事：

1. **随程序带上 `data/` 目录**，同时备齐对应编译器运行时库（桌面版另需 Qt 动态库）。Windows 与 Linux 端优先从可执行文件所在目录查表，其他本地平台则从当前工作目录查找。
2. **n-tuple 权重需单独携带**：[仓库附带的权重文件](../data/ntuple_einstein.bin)不会随构建自动复制。如需在仓库外演示 n-tuple 评估，请按[权重查找规则](NTUPLE.md#6-权重文件)自行安放或指定路径。
3. **Botzone 线上部署**：需将 `endgame4.bin` 上传至平台用户存储空间，详见[Botzone 协议](BOTZONE.md)。

## 无 GUI 构建

在无 Qt 环境，或仅需编译命令行、评测与平台程序时，建议使用独立的构建目录，避免覆盖桌面版缓存：

```sh
cmake -S . -B build/nogui -DCMAKE_BUILD_TYPE=Release -DEINSTEIN_BUILD_GUI=OFF
cmake --build build/nogui --parallel 8
ctest --test-dir build/nogui --output-on-failure
```

该配置跳过 Qt 查找、图形界面与全部 GUI 测试。若仅需编译 Botzone 入口，可进一步关闭测试：

```sh
cmake -S . -B build/botzone -DCMAKE_BUILD_TYPE=Release -DEINSTEIN_BUILD_GUI=OFF -DEINSTEIN_BUILD_TESTS=OFF
cmake --build build/botzone --target einstein_botzone --parallel 8
```

说明：`-DEINSTEIN_BUILD_TESTS=OFF` 仅关闭测试套件；若构建时不写 `--target`，配对赛、性能基准与离线训练器仍会一并编译。

## 常见构建与运行排错

| 现象 | 排查要点 |
| --- | --- |
| 配置阶段找不到 Qt 6 | 传入 `-DCMAKE_PREFIX_PATH=<Qt6 安装前缀>`，并确认 Qt 与 C++ 编译器属于同一套工具链 |
| Windows 下 `moc`、`rcc` 或程序启动报错 | 将对应 Qt 与 MinGW 工具链的 `bin` 目录加入 `PATH`，确保系统能解析运行时 DLL |
| 双击运行 `einstein_gui` 没有控制台输出 | Windows 下 Release 版链接 GUI 子系统；如需观察调试日志，请改用 Debug 构建 |
| 生成器或构建类型与预期不符 | 查阅构建目录中的 `CMakeCache.txt`；更换生成器时请直接使用全新空目录 |
| CTest 提示找不到测试 | 确认 `--test-dir` 指向正确目录且未关闭测试，并用 `ctest --test-dir build -N` 列出已注册用例 |

程序启动参数与存档路径见[使用说明](USAGE.md)；测试标签分组、用例结构与排障技巧见[测试指南](../tests/README.md)。

## 本地自检与 CI

提交改动前，推荐执行以下两道轻量本地自检：

```sh
cmake -P tools/check_repo.cmake
git diff --check
```

- **[仓库自检脚本](../tools/check_repo.cmake)**：仅依赖 CMake 与 Git，无需先编译即可扫描工作区中所有已纳入 Git 跟踪的文件——自动核查 UTF-8 BOM、制表符与行尾空白、`#pragma once` 保护、注释中是否残留审查编号、`HISTORY.md` 缺陷锚点引用、Markdown 相对路径有效性以及 `src/parse` 的头文件依赖边界。注意：新建文件需先 `git add` 进入索引后才会被纳入检查。
- **C++ 格式检查**：使用[格式配置](../.clang-format)顶部指定的 `clang-format` 基线版本，对改动过的 C++ 文件执行 `--dry-run --Werror`。这些维护工具仅服务于开发，无需随程序分发。
- **[持续集成流水线](../.github/workflows/ci.yml)**：Windows 任务在 Release 下覆盖“含 GUI / 无 GUI”双配置，并在 Debug 下验证无 GUI 构建；Linux 侧执行两项无 GUI 任务——其中 ASan + UBSan 检查失败将直接阻断 CI，普通 Linux GCC Release 任务用于持续观察跨平台移植性，失败时写入运行摘要。任意任务测试失败后，均可从对应构建产物中下载 CTest 完整日志。
