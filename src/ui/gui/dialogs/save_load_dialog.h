/// @file src/ui/gui/dialogs/save_load_dialog.h
/// @brief 存档对话框：一个类同时承担保存与读取两种形态。

#pragma once

#include <QLineEdit>
#include <QListWidget>
#include <optional>
#include <string>

#include "panel_dialog.h"
#include "storage/save_manager.h"

class QLabel;

namespace gui {

/// @brief 对话框形态：Save 需要输入名称，Load 必须从列表里选一项。
enum class DialogMode { Save, Load };

/// @brief 存档对话框，按 DialogMode 显示“保存”或“读取”两种界面。
///
/// 打开时查询存档列表。读取界面支持改名和删除，成功后刷新列表。
/// Save 模式下点击列表可回填名称，同名保存会先弹出覆盖确认；Load 模式下默认选中最近的一条。
class SaveLoadDialog : public PanelDialog {
    Q_OBJECT
public:
    /// @brief 按模式搭界面并加载已有存档列表。
    /// @param mode 保存还是读取
    /// @param parent 父控件，模态执行时以它为父窗口
    /// @throws std::runtime_error 数据库无法打开或存档列表查询失败；
    ///         构造期间就会查库，调用方必须捕获并提示用户
    explicit SaveLoadDialog(DialogMode mode, QWidget* parent = nullptr);

    /// @brief 取出输入框里的存档名（已去掉首尾空白）。
    /// @return Save 模式的存档名
    /// @throws std::logic_error 在 Load 模式调用；这是调用方违反契约，
    ///         不应伪装成合法的空名字
    [[nodiscard]] std::string get_save_name() const;

    /// @brief 取出列表里当前选中的存档名。
    /// @return 选中的名字；没有选中任何一项时返回 `std::nullopt`
    [[nodiscard]] std::optional<std::string> get_selected_name() const;

private slots:
    /// @brief 确认按钮：先做“名称非空 / 必须选中一项 / 同名覆盖确认”的校验，通过才 accept()。
    void on_confirm_clicked();

private:
    void add_management();
    void refresh_list(const QString& selected = {});
    void rename_selected();
    void delete_selected();

    DialogMode mode_;
    storage::SaveManager manager_{storage::kDefaultDbPath};
    QLabel* summary_ = nullptr;
    QListWidget* list_widget_ = nullptr;  ///< 已有存档名列表，内容来自 SaveManager::list_saves
    QLineEdit* name_input_ = nullptr;     ///< 仅 Save 模式创建的名称输入框
};

}  // namespace gui
