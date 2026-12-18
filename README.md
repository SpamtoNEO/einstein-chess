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

**基于 C++17 与 Qt6 的 5×5 爱因斯坦棋人机对弈程序**

图形界面和命令行都能布阵、对弈、管理存档。读档后可以查看此前的走子记录并继续对局。Botzone 入口用于平台比赛。

</div>

## 🖼️ 界面预览

<div align="center">
  <img src="docs/images/overview.png" alt="主菜单、布阵与对局界面" width="900">
</div>

## 📖 规则速览

红方先手，向右、下或右下走，目标是右下角。蓝方方向相反，目标是左上角。
**任一枚棋子走到自己的目标角，或吃光对方的棋子，即可获胜。**

1. 每回合先掷骰。点数对应的棋子还在，就只能动它。
2. 如果它已被吃掉，向两边各找最近的在场编号。例如掷出 3，己方只剩 1、2、5、6 时，可以选 2 或 5。
3. 选中的棋子前进一步，不能越界。落点上有棋子就吃掉它，**包括自己的棋子**。

完整布阵、骰点表与边界情况见[棋盘规则](docs/RULES.md)。

## 🚀 快速开始

需要 CMake ≥ 3.20、C 编译器和支持 C++17 的 C++ 编译器。GUI 还需要 Qt 6 Widgets。以下命令使用单配置生成器。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 8
./build/bin/einstein_gui    # 或 ./build/bin/einstein_cli
```

在图形界面按 `F1` 查看帮助。命令行运行 `./build/bin/einstein_cli -h`，或在主菜单和自己的回合输入 `help`。

构建时会自动生成四子残局表。复制桌面程序时请带上可执行文件旁的 `data/` 目录。
构建完成后用 `ctest --test-dir build --output-on-failure` 跑测试。
只需要单个程序或没有 Qt6 时，见[构建说明](docs/BUILD.md)。

## 📚 阅读指南

| 想了解什么 | 从这里开始 |
| --- | --- |
| 怎样开始一局棋 | [使用说明](docs/USAGE.md) · [棋盘规则](docs/RULES.md) |
| 一手棋从点击到判胜经历什么 | [架构说明](docs/ARCHITECTURE.md) · [设计取舍](docs/DESIGN.md) |
| 怎样保存对局或接入比赛平台 | [存档格式](docs/SAVE_FORMAT.md) · [Botzone 协议](docs/BOTZONE.md) |
| 怎样构建和验证程序 | [构建与排错](docs/BUILD.md) · [测试指南](tests/README.md) · [编码规范](docs/COMMENTING.md) |
| 怎样衡量 AI | [性能基准](docs/BENCHMARK.md) · [配对比赛](docs/MATCH.md) · [n-tuple 评估](docs/NTUPLE.md) |
| 怎样追溯已有工作 | [实验记录](docs/EXPERIMENTS.md) · [缺陷记录](docs/HISTORY.md) |

## 📂 项目结构

```text
.
├── .clang-format         # 格式基线，CI 用它做 --dry-run 检查
├── .github/workflows/    # CI：构建、测试与格式检查
├── data/                 # 可选的 n-tuple 评估权重
├── docs/                 # 使用、设计、开发与实验记录
├── src/
│   ├── core/             # 纯 C++：棋盘、规则、局面校验、对局对象
│   ├── ai/               # AI 档位、搜索与评估实现，只依赖 core
│   ├── parse/            # 文本与命令行切词，只依赖标准库
│   ├── storage/          # SQLite 封装与存档读写
│   └── ui/
│       ├── gui/          # Qt6 界面
│       ├── cli/          # 终端入口
│       └── botzone/      # Botzone 协议适配
├── tests/                # CTest 用例、固定输入与共享测试头
├── benchmarks/           # 单步耗时测量与 AI 换边配对比赛
├── tools/                # 四子表生成器、n-tuple 权重训练器与仓库自检
├── third_party/          # SQLite、nlohmann/json 与 miniaudio
├── CMakeLists.txt        # 构建选项、编译告警与产物目录
├── LICENSE
└── THIRD_PARTY_NOTICES.md
```

## ⚠️ 使用边界

- GUI 和 CLI 都能[选择电脑对手](docs/USAGE.md#选择电脑对手)。默认用“常规对弈”，也可以[自定义算法和参数](docs/USAGE.md#自定义对手)。
- 桌面版以 Windows + MSYS2 UCRT64 为主要验证环境。其他平台的验证范围见[构建说明](docs/BUILD.md)。
- 棋盘需要鼠标操作。窗口缩放期间，已显示的临时提示会保留弹出时的位置。

## 📄 许可证

本项目采用 [MIT 许可证](LICENSE)。第三方组件及素材的来源、许可和二进制分发注意事项见
[第三方说明](THIRD_PARTY_NOTICES.md)。

## 👥 作者与 AI 使用说明

**Spamton NEO** 发起项目，参与规则、命令行和对局逻辑的实现，负责设计取舍、验证和最终交付。
开发中使用 AI 编程助手讨论方案、编写和重构代码、设计测试、分析实验及整理文档。

应用图标和主要美术贴图由 AI 生成。两首配乐使用 Google DeepMind 的音乐生成模型 Lyria 4 创作。
音效的剪辑和合成有 AI 辅助，其中掷骰、落子、吃子和按钮声取材于实录。详见[素材来源](THIRD_PARTY_NOTICES.md#素材来源)。
