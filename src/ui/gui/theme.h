/// @file src/ui/gui/theme.h
/// @brief 自绘控件用色和样式变体。普通控件的配色见 style.qss。

#pragma once

#include <QColor>
#include <QRgb>
#include <QString>
#include <QStyle>
#include <QWidget>

class QApplication;

namespace gui::theme {

/// @brief 加载应用样式。没有微软雅黑时保留系统字体，样式表不可用时记录警告。
void apply(QApplication& app);

inline constexpr QRgb kTextHi = 0xFFFFFAF1;
inline constexpr QRgb kTextMid = 0xFFB5B9C1;
inline constexpr QRgb kAccent = 0xFFFFB442;
inline constexpr QRgb kGoldLight = 0xFFFFEDB1;

// 半透明格面保留底层纹理。
inline constexpr QRgb kCellLight = 0xBA59667A;
inline constexpr QRgb kCellDark = 0xB4242931;
inline constexpr QRgb kGridLine = 0x42FFFFFF;
inline constexpr QRgb kRim = 0xFFBCB6AB;
inline constexpr QRgb kMetalLight = 0xFFF0EBDF;
inline constexpr QRgb kMetalDark = 0xFF575962;

inline constexpr QRgb kPanel = 0xFF1C1D21;
inline constexpr QRgb kTrophyGlow = 0xFF684823;
inline constexpr QRgb kShieldGlow = 0xFF37404F;

/// @brief 把 ARGB 常量转成 Qt 画笔/画刷可用的 QColor。
inline QColor color(QRgb rgb) {
    return QColor::fromRgba(rgb);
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
