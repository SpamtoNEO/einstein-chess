/// @file tests/dice_widget_test.cpp
/// @brief 骰子控件回归：合法点数画点，非法点数画错误标记。
///
/// 直接渲染到 QImage 后统计深灰色像素，不依赖系统字体或截图比对。
/// 骰面是浅色、描边是中灰，只有骰点和非法点数的问号用这种深灰，因此像素统计
/// 恰好能把“画了点/问号”与“只有骰身”区分开。“没有骰子”只画虚线占位框，
/// 不该出现深灰像素；0 与 7 这类非法值必须画出可见标记，不能退化成空骰面。

#include "components/dice_widget.h"

#include <QApplication>
#include <QColor>
#include <QImage>
#include <cstddef>
#include <optional>

#include "test_support.h"

using test_support::expect;

namespace {

/// @brief 把骰子控件渲染到透明背景的 QImage，便于做像素级断言。
QImage render_dice(std::optional<int> value) {
    gui::DiceWidget widget;
    widget.resize(120, 120);
    widget.set_dice(value);

    QImage image(widget.size(), QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    widget.render(&image);
    return image;
}

/// @brief 统计接近骰点深灰（#151B24）的像素数，只数实心核心，抗锯齿边缘不算。
///
/// 骰身描边是中灰（#2B3547，红通道约 43），在“红通道 < 35”这一条上被排除，
/// 所以这个统计只覆盖骰点和非法点数的问号。
int count_dark_pixels(const QImage& image) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor color = image.pixelColor(x, y);
            if (color.alpha() > 200 && color.red() < 35 && color.green() < 45 &&
                color.blue() < 60) {
                ++count;
            }
        }
    }
    return count;
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    // 没有点数时只画虚线占位框，不能出现骰点。
    expect(count_dark_pixels(render_dice(std::nullopt)) == 0, "没有骰子时不画骰点");

    // 合法点数必须有可见骰点。
    expect(count_dark_pixels(render_dice(3)) > 0, "合法点数画出骰点");

    // 非法点数必须留下可见标记，否则和“没有骰子”难以区分。
    expect(count_dark_pixels(render_dice(0)) > 0, "非法点数 0 画出错误标记");
    expect(count_dark_pixels(render_dice(7)) > 0, "非法点数 7 画出错误标记");

    return test_support::finish();
}
