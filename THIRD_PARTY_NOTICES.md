# 第三方组件与许可证说明

本项目以 **MIT License** 发布，全文见[项目许可证](LICENSE)。下文依次列出算法参考、随仓库内置的第三方源码、视听素材来源、构建期依赖以及另行分发二进制时的合规提示。本文档用于说明与致谢，不构成法律意见；具体权利与义务请以各许可证原文为准。

## 算法参考

- **[期望搜索](src/ai/expectiminimax.cpp)与[竞速表](src/ai/race_eval.cpp)**：期望搜索的早期框架与竞速分布表的建表思路，参考了 Botzone 平台上公开的爱因斯坦棋程序。

## 仓库内置的第三方代码

以下组件随本仓库源码一同分发，分别遵守各自的上游许可。

### SQLite

- **版本**：3.54.1
- **许可证**：Public Domain（SQLite 作者已明确声明放弃版权）
- **位置**：`third_party/sqlite/`（以 amalgamation 单文件形式内置）
- **项目主页**：<https://www.sqlite.org/>
- **说明**：公有领域作品不要求署名或附带许可证文本，此处列出旨在保持透明并致谢上游。本项目未修改 SQLite 的许可证声明。

### miniaudio

- **版本**：[0.11.26](https://github.com/mackron/miniaudio/releases/tag/0.11.26)（作者：David Reid）
- **许可证**：MIT-0（采用其[许可证文件](third_party/miniaudio/LICENSE)中的 MIT-0 选项）
- **位置**：[third_party/miniaudio](third_party/miniaudio)（保留上游 C 源码与头文件）
- **用途**：为图形界面提供跨线程的背景音乐与音效混音播放。

### nlohmann/json

- **版本**：3.12.0
- **许可证**：MIT
- **位置**：`third_party/nlohmann/json.hpp`（单头文件内置）
- **项目主页**：<https://github.com/nlohmann/json>
- **版权声明**：Copyright (c) 2013-2026 Niels Lohmann

该组件的 MIT 许可证原文如下，随源码或二进制再分发时请完整保留：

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

### 图标与美术资源

[应用图标](src/ui/gui/resources/icons/app_icon.png)以及[美术图集](src/ui/gui/resources/art)中的主页插图、棋盘纹理、棋子、骰子与结算图案，均使用 OpenAI 的图像生成模型 **GPT Image 2.6** 生成。

在真实对局中，棋盘格几何尺寸、棋子编号以及合法落点提示由程序随窗口尺寸实时绘制，美术贴图仅作视觉呈现，不参与任何坐标判定或走法计算。

### 音乐与音效

两首背景配乐由项目作者使用 Google DeepMind 的音乐生成模型 [Lyria 4](https://deepmind.google/models/model-cards/lyria-4/) 创作，选定成品后进一步微调了段落音量与无缝循环接点；音效的截取、降噪、变调与合成在 AI 辅助下完成。全部[音频文件](src/ui/gui/resources/audio)均通过 Qt 资源系统编入可执行程序。

| 用途 | 文件 | 来源与处理说明 |
| --- | --- | --- |
| 主页与布阵配乐 | `menu.mp3` | 《The Last Hand Dealt》（Lyria 4 生成） |
| 对局配乐 | `game.mp3` | 《The Weighted Piece》（Lyria 4 生成） |
| 掷骰音效 | `dice.wav` | 2BACH 的 [Dice (1) pour on felt.wav](https://freesound.org/people/2BACH/sounds/185963/) |
| 落子、吃子与按钮声 | `move.wav`、`capture.wav`、`button.wav` | MattyCauldron 的 [Chess Pieces](https://freesound.org/people/MattyCauldron/sounds/765866/)；其中按钮声由两段碰撞声变调叠加而成 |
| 胜利提示音 | `victory.wav` | 独立合成的三音和弦 |

上述两份实录原始音频均采用 [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) 许可发布。游戏内置版本截取了适用片段，过滤低频底噪并统一了响度。

## 构建时依赖

以下组件不随本仓库分发，而由用户的构建环境自行提供；仅分发源码时无需在仓库中附带它们的许可证全文。

### Qt 6

- **版本**：6.11.2（本地开发与测试实测版本）；CI 通过 MSYS2 包管理器自动安装 Qt 6，不锁定小版本
- **使用模块**：`Core`、`Gui`、`Widgets`（均不在 Qt 的 GPL-only 模块清单内）
- **许可证**：LGPLv3（本项目按 LGPLv3 选项使用；Qt 同时提供 GPLv3 与商业许可）
- **获取与链接方式**：构建 GUI 时由 CMake 通过 `find_package(Qt6)` 查找系统环境，仓库不包含 Qt 的源码、DLL 或静态库；已验证的 MSYS2 构建默认动态链接 Qt，用户可自由替换 Qt 动态库
- **相关链接**：[项目主页](https://www.qt.io/) · [LGPLv3 原文](https://www.gnu.org/licenses/lgpl-3.0.html) · [GPLv3 原文](https://www.gnu.org/licenses/gpl-3.0.html) · [Qt 源码仓库](https://code.qt.io/)

### 编译器与构建工具

- **工具要求**：CMake ≥ 3.20、C 编译器、支持 C++17 的 C++ 编译器，以及所选生成器对应的构建工具（如 Ninja、Make 或 MSBuild）。这些工具不随源码分发。
- **验证环境**：Windows + MSYS2 UCRT64 下的 GCC 16.2 与 Qt 6.11，详见[构建与测试](docs/BUILD.md)。
- **运行时链接**：编译产出的二进制文件会链接对应工具链的运行时库，打包分发时的义务取决于实际选用的工具链，见下文说明。

## 分发二进制时

本仓库未提供预编译程序。如您自行打包可执行文件与依赖 DLL 对外分发，请按实际携带的组件逐项核对许可义务（Qt 部分亦可参阅 [Qt 的 LGPL 合规指南](https://www.qt.io/development/open-source-lgpl-obligations)）：

1. **Qt 动态库**：同时随包附带 LGPLv3 与 GPLv3 许可证全文，保留 Qt 的版权与许可声明，保持用户可自行替换 Qt 动态库的能力，提供对应版本 Qt 源码的获取途径或书面要约，并在显著位置注明程序使用了 Qt。
2. **编译器运行时**：
   - **GCC / MinGW-w64**：`libstdc++` 与 `libgcc` 采用 GPLv3 并附带 [GCC 运行库例外条款](https://github.com/gcc-mirror/gcc/blob/master/COPYING.RUNTIME)。符合例外条款时，项目自身的代码可继续采用 MIT 许可。若随包分发这两个 DLL，请附上许可与例外条款原文，并按分发方式核对 [GPLv3 第 6 节](https://github.com/gcc-mirror/gcc/blob/master/COPYING3#L217)关于提供对应源码的要求。另请核对所带 `libwinpthread` 和 MinGW-w64 运行时的许可，保留相应的版权与许可声明。
   - **MSVC**：按微软 Visual C++ 可再分发组件的许可条款处理。
   - **Clang / libc++**：遵循 Apache-2.0 WITH LLVM-exception。
3. **`windeployqt` 收集的间接依赖**：该工具除复制 Qt 本体外，还会带入 Qt 所依赖的多项第三方库，各自遵循独立许可。具体清单因 Qt 发行版而异，请以实际输出目录为准逐一核对。
4. **Windows 系统组件**：UCRT、`KERNEL32` 等属于操作系统组成部分，不属于随程序再分发的第三方内容。

后续新增第三方源码或调整构建依赖时，请同步维护本文件对应条目。
