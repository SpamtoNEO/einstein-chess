# 第三方组件与许可证说明

本项目以 **MIT License** 发布，全文见[项目许可证](LICENSE)。下文列出代码和素材来源、第三方组件与分发注意事项。
本文件不构成法律意见，具体义务以各许可证原文为准。

## 期望搜索与竞速表

[期望搜索](src/ai/expectiminimax.cpp)的早期实现和[竞速表](src/ai/race_eval.cpp)的建表方法
参考了 Botzone 上公开的爱因斯坦棋程序。

## 仓库内置的第三方代码

这些文件随仓库一起分发，各组件的许可见下文。

### SQLite

- **版本**：3.54.1
- **许可证**：Public Domain（SQLite 作者明确声明放弃版权）
- **位置**：`third_party/sqlite/`，以 amalgamation 形式内置
- **项目主页**：<https://www.sqlite.org/>
- **说明**：Public Domain 不要求署名或附带许可证文本；此处列出是出于透明与致谢。项目不修改 SQLite 的许可证声明。

### miniaudio

GUI 使用 David Reid 的 [miniaudio 0.11.26](https://github.com/mackron/miniaudio/releases/tag/0.11.26)
播放音乐和音效。仓库保留上游的 [C 源码和头文件](third_party/miniaudio)，采用其[许可证](third_party/miniaudio/LICENSE)中的 MIT-0 选项。

### nlohmann/json

- **版本**：3.12.0
- **许可证**：MIT
- **位置**：`third_party/nlohmann/json.hpp`，单头文件内置
- **项目主页**：<https://github.com/nlohmann/json>
- **版权声明**：Copyright (c) 2013-2026 Niels Lohmann

该组件的 MIT 许可证文本如下，随源码分发时请保留：

```text
MIT License

Copyright (c) 2013-2026 Niels Lohmann

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## 素材来源

[应用图标](src/ui/gui/resources/icons/app_icon.png)和[美术图集](src/ui/gui/resources/art)中的主页插图、棋盘纹理、棋子、骰子与结算图案使用 AI 生成。
在实际对局中，程序按窗口大小绘制棋盘格、棋子编号和可走位置。贴图不参与走法判断。

### 音乐与音效

项目作者使用 Google DeepMind 的音乐生成模型 [Lyria 4](https://deepmind.google/models/model-cards/lyria-4/) 生成两首配乐，
选定版本后调整段落音量和循环接点。音效剪辑、处理和合成有 AI 辅助。
[音频文件](src/ui/gui/resources/audio)随程序内置。

| 用途 | 文件 | 来源与处理 |
| --- | --- | --- |
| 主页与布阵配乐 | `menu.mp3` | 《The Last Hand Dealt》 |
| 对局配乐 | `game.mp3` | 《The Weighted Piece》 |
| 掷骰 | `dice.wav` | 2BACH 的 [Dice (1) pour on felt.wav](https://freesound.org/people/2BACH/sounds/185963/) |
| 落子、吃子、按钮 | `move.wav`、`capture.wav`、`button.wav` | MattyCauldron 的 [Chess Pieces](https://freesound.org/people/MattyCauldron/sounds/765866/)。按钮声由两段碰撞声变调后叠加 |
| 胜利提示 | `victory.wav` | 单独合成的三音和弦 |

两份原始录音均标注 [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)。游戏版截取片段，过滤低频杂音并调整音量。

## 构建时依赖

这些组件不随仓库分发，由构建环境提供。只使用源码时，不需要在仓库里附带它们的许可证全文。

### Qt 6

- **版本**：6.11.2（开发与测试环境实测版本）；CI 由 MSYS2 包管理器安装 Qt6，不固定小版本
- **使用模块**：Core、Gui、Widgets
- **许可证**：LGPLv3（本项目按 Qt 的 LGPLv3 选项使用；Qt 同时提供 GPLv3 与商业许可）
- **获取方式**：构建 GUI 时由 CMake 的 `find_package(Qt6)` 在用户环境中查找；仓库不包含 Qt 的源码、DLL 或静态库
- **链接方式**：本项目验证的 MSYS2 构建动态链接 Qt，用户可替换 Qt 库
- **项目主页**：<https://www.qt.io/>
- **LGPLv3 文本**：<https://www.gnu.org/licenses/lgpl-3.0.html>
- **GPLv3 文本**：<https://www.gnu.org/licenses/gpl-3.0.html>
- **Qt 源码**：<https://code.qt.io/>
- **说明**：本项目使用的 Core、Gui、Widgets 不在 Qt 的 GPL-only 模块清单内。

### 编译器与构建工具

- **构建工具**：CMake ≥3.20、支持 C++17 的编译器、Ninja 或 Make。它们不随仓库分发，其许可证不约束本项目的源码。
- **验证环境**：Windows + MSYS2 UCRT64 的 GCC 16.2 与 Qt 6.11，详见 [构建说明](docs/BUILD.md)。
- **运行时**：生成的二进制会链接编译器运行时，分发时的义务取决于实际工具链，见下一节。

## 分发二进制时

本仓库提供源码。若另行打包程序与 DLL，请按实际包含的组件核对许可。Qt 部分可参阅 [Qt 的 LGPL 说明](https://www.qt.io/development/open-source-lgpl-obligations)。

1. **Qt**：附 LGPLv3 与 GPLv3 两份文本，保留 Qt 的版权与许可证声明，保留用户替换 Qt 动态库的能力，提供 Qt 源码的获取方式或书面要约，并在显著位置说明该二进制使用了 Qt。
2. **编译器运行时**：GCC/MinGW-w64 的 `libstdc++` 与 `libgcc` 为 GPLv3 加 GCC Runtime Library Exception，例外条款让本项目自身不受 GPL 约束，但单独分发这两个 DLL 要附 GPLv3 文本，并按 GPLv3 第 6 节提供源码或书面要约；`libwinpthread` 与 mingw-w64 运行时为 BSD 式许可，需保留版权与许可声明。MSVC 运行时按微软的可再分发条款处理；Clang/libc++ 为 Apache-2.0 WITH LLVM-exception。
3. **`windeployqt` 复制的内容**：除 Qt 库外还会带上 Qt 的第三方依赖，每个组件各有许可证。清单随 Qt 发行版而变，以 `windeployqt` 的实际输出为准。
4. **Windows 系统组件**：UCRT、KERNEL32 等属于操作系统，不属于再分发内容。

新增第三方代码或调整依赖时，同步更新本文件对应的条目。
