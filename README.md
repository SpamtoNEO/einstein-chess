# ♟️ 爱因斯坦棋 (Einstein Chess)

<div align="center">

[![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg?style=flat-square&logo=c%2B%2B)](https://isocpp.org/)
[![Qt 6](https://img.shields.io/badge/Qt-6-green.svg?style=flat-square&logo=qt)](https://www.qt.io/)
[![SQLite](https://img.shields.io/badge/SQLite-3-blue.svg?style=flat-square&logo=sqlite)](https://sqlite.org/)
[![nlohmann/json](https://img.shields.io/badge/nlohmann%2Fjson-3-ff69b4.svg?style=flat-square)](https://github.com/nlohmann/json)
[![CMake](https://img.shields.io/badge/CMake-3.20+-red.svg?style=flat-square&logo=cmake)](https://cmake.org/)
[![Verified on Windows · MSYS2 UCRT64](https://img.shields.io/badge/Verified-Windows%20%C2%B7%20MSYS2%20UCRT64-lightgrey.svg?style=flat-square)](docs/BUILD.md)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg?style=flat-square)](LICENSE)
[![CI](https://github.com/SpamtoNEO/einstein-chess/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/SpamtoNEO/einstein-chess/actions/workflows/ci.yml)

**基于 C++17 与 Qt 6 的 5×5 爱因斯坦棋人机对弈系统**

桌面图形界面、终端命令行与 Botzone 竞技适配层共用同一套规则内核与 AI 引擎。<br>
支持自由布阵、多策略对弈、可重演 SQLite 存档与精确四子残局求解。

</div>

## 🖼️ 界面预览

<div align="center">
  <img src="docs/images/overview.png" alt="主菜单、布阵与对局界面" width="900">
</div>

## ✨ 项目一览

- **三端同核，各司其职**：图形界面（`einstein_gui`）与命令行（`einstein_cli`）完整支持布阵、对弈、存档管理与读档回看走子记录；平台入口（`einstein_botzone`）采用长时运行 JSON 协议，专用于 Botzone 比赛。
- **多路径 AI 引擎**：内置期望搜索（Expectiminimax）、蒙特卡洛树搜索（MCTS）、有界状态图搜索及贪婪、防守、随机等基线策略；支持竞速分布表与离线训练的 n-tuple 价值网络，并默认接入预先求解的四子残局表。
- **可追溯、可复现的工程化设计**：玩家存档以“起点局面 + 逐手走法 + 随机流进度”存入 SQLite，读档时逐手重演而非信任裸盘面；配套性能基准、换边配对赛、离线训练器与自动化仓库自检。

## 📖 规则速览

5×5 棋盘上，红方先手，沿右、下、右下三个方向逼近右下角；蓝方方向相反，目标为左上角。**率先将任一枚己方棋子送入目标角，或吃光对方全部棋子的一方获胜。**

1. **掷骰点名**：每回合先掷六面骰。若点数对应的己方棋子仍在场上，本回合只能移动它。
2. **缺号邻近**：若该编号已出局，则分别向更小和更大的方向寻找最近的在场编号。例如掷出 `3`、己方只剩 `{1, 2, 5, 6}` 时，可在 `2` 号与 `5` 号之间择一而行。
3. **落子吃子**：所选棋子沿前进方向走一格，不可越界。落点上原有的棋子将被移除——**包括己方棋子**，主动“自吃”以精简编号、提高领跑子出手概率，正是爱因斯坦棋的核心战术之一。

完整的初始布阵区、骰点对照表与边界判例见[棋盘规则](docs/RULES.md)。

## 🚀 快速开始

构建需要 CMake ≥ 3.20、C 编译器与支持 C++17 的 C++ 编译器；桌面界面另需 Qt 6 Widgets。以下命令适用于单配置生成器：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 8
./build/bin/einstein_gui    # 启动图形界面；或运行 ./build/bin/einstein_cli 进入命令行
```

- **查阅帮助**：图形界面中随时按 `F1` 打开帮助面板；命令行运行 `./build/bin/einstein_cli -h`，或在主菜单及己方回合输入 `help`。
- **残局表与数据目录**：构建时会自动生成四子残局表（`data/endgame4.bin`）。跨目录或换机复制桌面程序时，请一并带上可执行文件旁的 `data/` 目录。
- **运行测试**：构建完成后执行 `ctest --test-dir build --output-on-failure` 验证全套回归用例。
- **按需裁剪**：仅构建单个目标或在无 Qt 6 环境下编译，请参阅[构建与测试](docs/BUILD.md)。

## 📚 阅读指南

| 你想了解什么 | 推荐入口 |
| --- | --- |
| 怎么上手玩一局、认识所有规则细节 | [使用说明](docs/USAGE.md) · [棋盘规则](docs/RULES.md) |
| 一手棋从落点点击到判胜结算经历了什么 | [架构说明](docs/ARCHITECTURE.md) · [设计取舍](docs/DESIGN.md) |
| 对局如何存入 SQLite、如何接入 Botzone 平台 | [存档格式](docs/SAVE_FORMAT.md) · [Botzone 协议](docs/BOTZONE.md) |
| 如何编译、排错、运行测试与遵守代码规范 | [构建与测试](docs/BUILD.md) · [测试指南](tests/README.md) · [编码规范](docs/COMMENTING.md) |
| 如何测量延迟、组织配对赛与训练评估网络 | [性能基准](docs/BENCHMARK.md) · [配对比赛](docs/MATCH.md) · [n-tuple 评估](docs/NTUPLE.md) |
| 如何追溯关键实验数据与历史缺陷修复 | [实验台账](docs/EXPERIMENTS.md) · [缺陷台账](docs/HISTORY.md) |

## 📂 项目结构

```text
.
├── .clang-format         # C++ 排版基线，CI 据此执行 --dry-run 检查
├── .github/workflows/    # GitHub Actions CI：多环境构建、测试、Sanitizer 与格式检查
├── data/                 # 随仓库附带的可选 n-tuple 评估权重
├── docs/                 # 使用、规则、架构、设计、评测与历史记录文档
├── src/
│   ├── core/             # 纯 C++ 核心层：棋盘、规则、局面校验与对局状态机
│   ├── ai/               # AI 预设、搜索算法与静态评估实现，仅依赖 core
│   ├── parse/            # 命令行与文本解析工具，仅依赖标准库
│   ├── storage/          # SQLite 封装与事务化存档编解码
│   └── ui/
│       ├── gui/          # Qt 6 桌面界面与音频播放
│       ├── cli/          # 终端交互与现场复现入口
│       └── botzone/      # Botzone 长时运行 JSON 协议适配层
├── tests/                # CTest 回归套件、固定脚本输入与共享测试辅助头
├── benchmarks/           # 固定局面单步耗时基准与换边配对赛工具
├── tools/                # 四子残局表生成器、n-tuple 离线训练器与仓库自检脚本
├── third_party/          # 内置源码：SQLite、nlohmann/json 与 miniaudio
├── CMakeLists.txt        # 构建选项、严格告警配置与产物布局
├── LICENSE
└── THIRD_PARTY_NOTICES.md
```

## ⚠️ 使用边界

- **对手选择与自定义**：GUI 与 CLI 均支持自由[选择电脑对手](docs/USAGE.md#选择电脑对手)，默认采用“常规对弈”，也可进一步[自定义算法和参数](docs/USAGE.md#自定义对手)。
- **平台验证范围**：桌面版以 Windows + MSYS2 UCRT64 为主要验证环境；Linux 等其他平台的覆盖边界见[构建与测试](docs/BUILD.md)。
- **界面交互限制**：图形棋盘依赖鼠标完成选子与落子（纯键盘操作可使用命令行版）；窗口缩放期间，当前已弹出的临时提示会保持弹出时的坐标位置。

## 📄 许可证

本项目以 [MIT 许可证](LICENSE) 发布。第三方代码、视听素材的来源与许可，以及打包分发二进制时的合规要点，请查阅[第三方说明](THIRD_PARTY_NOTICES.md)。

## 👥 作者与 AI 使用说明

**Spamton NEO** 发起本项目，深度参与规则、命令行及对局逻辑实现，并主导整体设计取舍、验证与最终交付。开发过程中借助 AI 编程助手协作讨论架构方案、编写与重构代码、设计测试用例、分析对照实验以及整理技术文档。

在视听素材方面，应用图标与主要美术贴图由 OpenAI 的图像生成模型 **GPT Image 2.6** 生成；两首背景配乐由 Google DeepMind 的音乐生成模型 **Lyria 4** 创作；音效的剪辑、降噪与合成亦在 AI 辅助下完成，其中掷骰、落子、吃子与按钮声取材于 CC0 实录录音。完整出处与处理说明见[素材来源](THIRD_PARTY_NOTICES.md#素材来源)。
