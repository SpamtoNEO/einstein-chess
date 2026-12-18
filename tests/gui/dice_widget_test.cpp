/// @file tests/gui/dice_widget_test.cpp
/// @brief 验证图集顺序，以及未掷骰和非法输入的独立显示。

#include "components/dice_widget.h"

#include <QApplication>
#include <QImage>
#include <optional>

#include "core/dice.h"
#include "test_support.h"

using test_support::expect;

namespace {

QImage render_dice(gui::DiceWidget& widget, std::optional<int> value) {
    widget.set_dice(value);
    QImage image(widget.size(), QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    widget.render(&image, {}, {}, QWidget::DrawChildren);
    return image;
}

// 只看骰面内部，避开阴影和边缘。点数越多，深色骰点覆盖的面积应越大。
int pip_area(const QImage& image) {
    int area = 0;
    for (int y = image.height() / 5; y < image.height() * 7 / 10; ++y) {
        for (int x = image.width() / 4; x < image.width() * 3 / 4; ++x) {
            const auto pixel = image.pixel(x, y);
            if (qAlpha(pixel) > 200 && qGray(pixel) < 80) {
                ++area;
            }
        }
    }
    return area;
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    gui::DiceWidget widget;
    widget.resize(widget.height(), widget.height());
    const QImage empty = render_dice(widget, std::nullopt);
    const QImage invalid = render_dice(widget, 0);
    expect(invalid != empty, "非法点数与未掷骰可以区分");
    expect(render_dice(widget, core::kDiceFaceCount + 1) == invalid, "越界点数显示相同的错误标记");

    int previous = 0;
    for (int n = 1; n <= core::kDiceFaceCount; ++n) {
        const int area = pip_area(render_dice(widget, n));
        expect(area > previous, "按点数顺序显示六个不同骰面");
        previous = area;
    }
    expect(render_dice(widget, std::nullopt) == empty, "回合结束后清除上次的骰面");
    return test_support::finish();
}
