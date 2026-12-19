/// @file src/ui/gui/dialogs/save_load_dialog.h
/// @brief 存档对话框：一个类同时承担保存与读取两种形态。

#pragma once

#include <QLineEdit>
#include <QListWidget>
#include <cstdint>
#include <optional>

#include "panel_dialog.h"
#include "storage/save_manager.h"

class QLabel;

namespace gui {

/// @brief 传入暂停时的对局副本就保存，未传入时提供读取、改名和删除。
/// 只有写库成功或已选定读取对象时，弹窗才返回 Accepted。
class SaveLoadDialog : public PanelDialog {
    Q_OBJECT
public:
    /// @param pending 要保存的对局，读档时留空
    /// @param parent 父控件
    /// @throws std::runtime_error 数据库无法打开或存档列表查询失败
    explicit SaveLoadDialog(std::optional<storage::SavedGame> pending = std::nullopt,
                            QWidget* parent = nullptr);

    /// @brief 取出实际选中的存档。仅有键盘焦点时返回空值。
    [[nodiscard]] std::optional<storage::SaveEntry> selected_save() const;

    /// @brief 重演选中的对局，在读取自选权重前让玩家核对路径。
    /// @return 已恢复的对局。没有选中存档或取消选择权重时返回空。
    /// @throws std::runtime_error 存档已被删除、记录损坏或读取失败。
    [[nodiscard]] std::optional<storage::SavedGame> load_selected();

private slots:
    /// @brief 提交当前操作。取消覆盖或写入失败时保留窗口和输入。
    void on_confirm_clicked();

private:
    void add_management();
    void refresh_list(std::optional<std::int64_t> selected = std::nullopt);
    void rename_selected();
    void delete_selected();

    std::optional<storage::SavedGame> pending_;
    storage::SaveManager manager_{storage::kDefaultDbPath};
    QLabel* summary_ = nullptr;
    QListWidget* list_widget_ = nullptr;  ///< 每行保留对应的存档 ID 和原名
    QLineEdit* name_input_ = nullptr;     ///< 仅 Save 模式创建的名称输入框
};

}  // namespace gui
