# 构建与测试

在仓库根目录执行命令。需要 C 和 C++ 编译器、CMake 3.20 或更高版本以及对应的构建工具。
项目代码使用 C++17，内置的 SQLite 和 miniaudio 使用 C。
默认构建还需要 Qt6 Widgets。仓库已附 SQLite、nlohmann/json 和 miniaudio 源码。
GUI 把[美术与音频素材](../THIRD_PARTY_NOTICES.md#素材来源)编入程序，无需安装 Qt Multimedia 或另行复制图片和音频。

## 从零构建

以下命令适用于单配置生成器。本机在 Windows 的 MSYS2 UCRT64 环境下用 GCC 和 Qt 6 验证。
如需指定生成器，可在首次配置时加 `-G "MinGW Makefiles"`。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

并行度按机器的内存和 CPU 调整。单配置构建的程序位于 `build/bin/`。
Visual Studio 等多配置生成器在构建时加 `--config Release`，测试时加 `-C Release`，程序位于 `build/bin/Release/`。
优化级别沿用所选工具链和构建配置。复测历史耗时时，请使用[基准命令](BENCHMARK.md#在当前版本测量)显式指定 GCC 的 `-O2`。

## 只构建需要的程序

日常开发推荐完整构建，便于运行所有测试。只准备课程演示时，在完成配置后指定目标即可。

```sh
cmake --build build --target einstein_gui --parallel 8
```

| 用途 | 目标 |
| --- | --- |
| 图形对局和课程展示 | `einstein_gui` |
| 终端对局和复现 GUI 快照 | `einstein_cli` |
| 本地验证平台请求和响应 | `einstein_botzone` |
| 测量单步延迟或对比棋力 | `einstein_benchmark`、`einstein_match` |
| 离线训练 | `einstein_train_ntuple` |
| 单独生成四子表 | `einstein_endgame_table` |

构建 GUI、CLI、Botzone 或配对赛时会自动运行[生成器](../tools/endgame_build.cpp)，在可执行文件旁写出
`data/endgame4.bin`（约 52 MiB）。文件缺失或生成器更新后才会重建。若校验失败，删除损坏的
`endgame4.bin` 后再构建。生成的表不进 Git。

换电脑演示时保留程序旁的 `data/` 目录，另备编译器运行库，图形界面还需 Qt。
Windows 和 Linux 从可执行文件旁查表，其他本地平台从工作目录查表。
[仓库中的权重](../data/ntuple_einstein.bin)不会自动复制。若要在仓库外演示 n-tuple，还需按[权重查找规则](NTUPLE.md#6-权重文件)另行放置。
Botzone 需要把表上传到用户存储空间，设置见[协议说明](BOTZONE.md)。

## 无 GUI 构建

没有 Qt 或只需要终端与比赛程序时，单独使用一个构建目录，避免覆盖桌面版配置。

```sh
cmake -S . -B build/nogui -DCMAKE_BUILD_TYPE=Release -DEINSTEIN_BUILD_GUI=OFF
cmake --build build/nogui --parallel 8
ctest --test-dir build/nogui --output-on-failure
```

此配置跳过 Qt、图形界面和 GUI 测试。如果只想验证 Botzone 入口，可使用单独的目录。

```sh
cmake -S . -B build/botzone -DCMAKE_BUILD_TYPE=Release -DEINSTEIN_BUILD_GUI=OFF -DEINSTEIN_BUILD_TESTS=OFF
cmake --build build/botzone --target einstein_botzone --parallel 8
```

`EINSTEIN_BUILD_TESTS=OFF` 只关闭测试。省略 `--target` 时，比赛、基准和训练工具仍会一起编译。

## 运行与排错

| 现象 | 检查方法 |
| --- | --- |
| 配置时找不到 Qt6 | 指定 `-DCMAKE_PREFIX_PATH=<Qt6 安装前缀>`，确认 Qt 和编译器来自匹配的工具链 |
| Windows 下 `moc`、`rcc` 或程序启动失败 | 把对应 Qt 和 MinGW 工具链的 `bin` 加入 `PATH`，确认能找到运行时 DLL |
| 双击图形程序没有控制台 | Windows 的 Release 版使用 GUI 子系统。查看调试输出时用 Debug 构建 |
| 生成器或构建类型与预期不同 | 检查构建目录中的 `CMakeCache.txt`。切换生成器时换一个空目录 |
| CTest 找不到测试 | 确认目录正确、测试已启用，并用 `ctest --test-dir build -N` 查看实际注册项 |

启动方式与存档位置见[使用说明](USAGE.md)。测试分组、用例示例和排查方法见[测试指南](../tests/README.md)。

## 本地自检与 CI

```sh
cmake -P tools/check_repo.cmake
git diff --check
```

[仓库自检](../tools/check_repo.cmake) 使用 CMake 和 Git，读取工作区中已跟踪的文件。
它检查文本空白和 BOM、头文件保护、注释中的审查编号、缺陷引用、文档相对路径和
`parse` 的头文件依赖。它不编译程序。新文件加入 Git 索引后才会纳入检查。

检查 C++ 排版时，用[项目指定版本](../.clang-format)的 `clang-format` 对改动的文件执行
`--dry-run --Werror`。这些维护工具不用随游戏分发。

[持续集成配置](../.github/workflows/ci.yml) 定义了构建与检查任务。Windows 在 Release 下测试
带界面和无界面两种构建，Debug 下测试无界面构建。Linux 的两项任务都关闭 GUI。
ASan/UBSan 检查失败会使 CI 失败，普通 GCC Release 构建仍用于观察移植问题，失败会写入运行摘要。
测试失败后可从对应任务的产物下载 CTest 日志。
