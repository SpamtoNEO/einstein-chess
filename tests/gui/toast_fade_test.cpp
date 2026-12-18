/// @file tests/gui/toast_fade_test.cpp
/// @brief 读取提示条的透明度和可见性，验证淡入、淡出和中途重显。

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QLabel>

#include "components/toast_widget.h"
#include "gui_fixture.h"
#include "qt_wait.h"
#include "test_support.h"

using test_support::expect;

namespace {

void check_long_message(QWidget& parent, gui::ToastWidget& toast) {
    const QString message(150, QLatin1Char('W'));
    toast.show_message(message);
    auto* label = toast.findChild<QLabel*>(QStringLiteral("toast"));
    if (!label) {
        expect(false, "提示条包含消息标签");
        return;
    }
    const auto hit = [&] { return parent.childAt(label->mapTo(&parent, label->rect().center())); };
    expect(label->text() != message && label->toolTip() == message && hit() == label,
           "省略长消息后鼠标能悬停到带全文的标签");
    expect(label->fontMetrics().horizontalAdvance(label->text()) <= label->contentsRect().width(),
           "省略号能放进提示条");
    toast.show_message(QStringLiteral("保存成功"));
    expect(label->toolTip().isEmpty() && !hit(), "换回短消息后不再拦住棋盘点击");
    toast.hide_now();
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    test_support::apply_gui_theme(app);

    QWidget parent;
    parent.resize(400, 300);
    parent.show();
    app.processEvents();

    gui::ToastWidget toast(&parent);
    check_long_message(parent, toast);
    auto* opacity = toast.findChild<QGraphicsOpacityEffect*>();
    expect(opacity != nullptr, "Toast 持有透明度效果");
    if (opacity == nullptr) {
        return 1;
    }

    // 停留 300ms：等真实动画到全不透明，不按固定时长猜测。
    toast.show_message(QStringLiteral("保存成功"), 300);
    expect(toast.isVisible(), "Toast 立即显示");
    expect(toast.width() > 0 && toast.height() > 0, "Toast 尺寸随内容");
    expect(test_support::wait_until([&] { return opacity->opacity() > 0.99; }, 2000,
                                    "淡入到完全不透明"),
           "淡入到完全不透明");

    expect(test_support::wait_until([&] { return !toast.isVisible(); }, 3000, "停留加淡出后隐藏"),
           "停留加淡出后隐藏");

    // 在第一条消息淡出时显示第二条，旧动画不能继续把新消息隐藏。
    toast.show_message(QStringLiteral("第一条"), 400);
    expect(test_support::wait_until([&] { return toast.isVisible() && opacity->opacity() > 0.99; },
                                    2000, "第一条提示完成淡入"),
           "第一条提示完成淡入");
    expect(test_support::wait_until([&] { return toast.isVisible() && opacity->opacity() < 0.99; },
                                    2000, "第一条开始淡出"),
           "第一条开始淡出");
    toast.show_message(QStringLiteral("第二条"), 3000);
    expect(test_support::wait_until([&] { return toast.isVisible() && opacity->opacity() > 0.99; },
                                    2000, "重显后回到完全不透明"),
           "重显后回到完全不透明");
    expect(opacity->opacity() > 0.99, "重显后提示保持不透明");

    return test_support::finish();
}
