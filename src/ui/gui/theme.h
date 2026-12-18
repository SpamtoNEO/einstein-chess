/// @file src/ui/gui/theme.h
/// @brief 界面配色的唯一定义处，以及给控件打“样式变体”的小工具。
///
/// 颜色在这里定义一次，有两个使用方：
/// - C++ 自绘控件（棋盘、骰子、走子记录）直接引用这些常量；
/// - style.qss 里写的是同一组值的十六进制字面量（QSS 读不到 C++ 常量）。
/// 改色时两处同步；style.qss 顶部的“配色总表”就是对照表。
///
/// 约定：红/蓝只表示阵营，界面其它地方一律不用这两个色相；琥珀色表示
/// “现在可以操作”（主按钮、可动棋子、可达落点）。这条约定让玩家不必记两套颜色。

#pragma once

#include <QColor>
#include <QRgb>
#include <QString>
#include <QStyle>
#include <QWidget>

namespace gui::theme {

// ---- 背景：由深到浅四层，内容越靠上层数越高 ----
inline constexpr QRgb kBg0 = 0xFF0F1319;  ///< 窗口底色
inline constexpr QRgb kBg1 = 0xFF151B24;  ///< 面板底色
inline constexpr QRgb kBg2 = 0xFF1D2531;  ///< 浮起控件（输入框、列表、卡片）
inline constexpr QRgb kBg3 = 0xFF27303F;  ///< 悬停态

inline constexpr QRgb kLine = 0xFF2B3547;  ///< 分隔线与描边

// ---- 文字三级 ----
inline constexpr QRgb kTextHi = 0xFFE7EDF5;   ///< 主文字、状态栏
inline constexpr QRgb kTextMid = 0xFF93A1B6;  ///< 次文字、说明
inline constexpr QRgb kTextLow = 0xFF7C8AA3;  ///< 弱文字、页脚（深底上 4.6:1，满足辅助文字对比度）

// ---- 强调色：只表示“当前可操作” ----
inline constexpr QRgb kAccent = 0xFFE0A84E;
inline constexpr QRgb kAccentHover = 0xFFEFBB69;
inline constexpr QRgb kAccentPress = 0xFFC08F3D;

// ---- 结算插画 ----
inline constexpr QRgb kTrophyLight = 0xFFFFF2BD;  ///< 奖杯高光
inline constexpr QRgb kTrophyGlow = 0xFF453624;   ///< 奖杯背后的暖光

// ---- 阵营：只用于棋盘与阵营徽标 ----
inline constexpr QRgb kRed = 0xFFE05A4E;
inline constexpr QRgb kRedLight = 0xFFEA6A5D;
inline constexpr QRgb kRedDark = 0xFF9E3128;
inline constexpr QRgb kBlue = 0xFF4E93DC;
inline constexpr QRgb kBlueLight = 0xFF74AEEB;
inline constexpr QRgb kBlueDark = 0xFF2A5D93;

// ---- 棋盘 ----
inline constexpr QRgb kCellLight = 0xFF333C4C;  ///< 浅格
inline constexpr QRgb kCellDark = 0xFF232B38;   ///< 深格
inline constexpr QRgb kGridLine = 0x0DFFFFFF;   ///< 网格线：白色 5% 不透明

// ---- 骰子 ----
inline constexpr QRgb kDiceFace = 0xFFE9EEF6;         ///< 骰身：浅色，与深色骰点形成对比
inline constexpr QRgb kPlaceholderLine = 0x2EFFFFFF;  ///< 未掷骰时的虚线占位框

/// @brief 把 ARGB 常量转成 Qt 画笔/画刷可用的 QColor。
inline QColor color(QRgb rgb) {
    return QColor(rgb);
}

/// @brief 给控件设置样式变体，让 QSS 里的 `[variant="..."]` 选择器命中。
///
/// 写法示例：`QPushButton[variant="primary"] { ... }`。
/// @note 动态属性改了之后 Qt 不会自动重新匹配样式表，必须手动 unpolish + polish
///       一次，否则颜色要到下次重绘才变（甚至不变）。这一步很容易忘，所以封装在这里。
inline void set_variant(QWidget* widget, const QString& variant) {
    if (widget == nullptr) {
        return;
    }
    widget->setProperty("variant", variant);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

}  // namespace gui::theme
