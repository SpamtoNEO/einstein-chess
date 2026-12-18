/// @file src/parse/args.h
/// @brief 命令行参数扫描：把 `argv` 依次切成"选项 + 值"或"位置参数"。
///
/// 只负责**切分与分类**：识别 `--名字 值` 与 `--名字=值` 两种写法、把 `-h` 视作
/// `--help`、用 `--` 结束选项扫描、判定缺少值、拒绝未知选项、判定不要值的选项多给了值。
/// 具体取值是否合法、错误文案怎么写，由各工具自己决定 —— 那些属于该工具对用户的承诺，
/// 测试也按工具分别断言。
///
/// 不依赖 Qt、SQLite 或游戏核心，任何命令行程序都可以直接使用。
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace parse {

/// @brief 一个被接受的选项：名字（含 `--`）、是否需要值、帮助里的占位符。
struct OptionSpec {
    std::string_view name;        ///< 形如 `--seed`
    bool takes_value = false;     ///< 为 true 时，值可以跟在后面或用 `=` 连接
    std::string_view value_hint;  ///< 帮助里的占位符，如 `<n>`；无值选项留空
};

/// @brief 依次读取 argv 的游标。
/// @note 选项名与值都以 `std::string_view` 指向原始 argv 内存，调用方不得保存超过 argv 生命期。
class Args {
public:
    /// @brief 扫描结果。
    enum class Status {
        Option,           ///< 读到一个已知选项，`option` 有效
        Positional,       ///< 普通参数或终止符之后的任意文本
        Unknown,          ///< 选项不在清单里
        MissingValue,     ///< 要值的选项后面没有值
        UnexpectedValue,  ///< 不要值的选项却写了 `=值`
        Done,             ///< 参数已读完
    };

    /// @brief 一次扫描的结果。
    struct Option {
        std::string_view name;   ///< 选项名，含 `--`
        std::string_view value;  ///< 选项值；无值选项为空
        bool has_value = false;  ///< 是否带值
    };

    /// @param argc 参数个数（含程序名）
    /// @param argv 参数数组
    /// @param specs 本工具接受的选项清单
    template <std::size_t N>
    Args(int argc, char* const argv[], const std::array<OptionSpec, N>& specs)
        : argc_(argc), argv_(argv), specs_(specs.data()), spec_count_(N) {
    }

    /// @brief 读下一个参数。
    /// @param option 结果写入这里；`Unknown`/`MissingValue` 时只有 `name` 有效
    [[nodiscard]] Status next(Option& option);

    /// @brief 跳过选项终止符后取一个位置参数。遇到选项时保留给 next() 处理。
    [[nodiscard]] bool take_positional(std::string_view& value);

    /// @brief 由选项清单拼出的"可用: ..."正文，如 `--seed <n>, --db <路径>`。
    [[nodiscard]] std::string usage() const;

private:
    [[nodiscard]] const OptionSpec* find(std::string_view name) const;

    int argc_;
    char* const* argv_;
    int index_ = 1;
    bool end_of_options_ = false;
    const OptionSpec* specs_;
    std::size_t spec_count_;
};

/// @brief 选项、帮助别名和终止符都不能充当前一个选项的值。字面值可用等号传入。
[[nodiscard]] inline bool looks_like_option(std::string_view text) {
    return text == "-h" || text.substr(0, 2) == "--";
}

inline bool Args::take_positional(std::string_view& value) {
    if (!end_of_options_ && index_ < argc_ && std::string_view(argv_[index_]) == "--") {
        end_of_options_ = true;
        ++index_;
    }
    if (index_ >= argc_ || (!end_of_options_ && looks_like_option(argv_[index_]))) {
        return false;
    }
    value = argv_[index_++];
    return true;
}

inline Args::Status Args::next(Option& option) {
    option = Option{};
    if (take_positional(option.value)) {
        option.has_value = true;
        return Status::Positional;
    }
    if (index_ >= argc_) {
        return Status::Done;
    }
    const std::string_view token(argv_[index_]);
    if (token == "-h") {
        ++index_;
        if (find("--help") == nullptr) {
            option.name = token;
            return Status::Unknown;
        }
        option.name = "--help";
        return Status::Option;
    }

    std::string_view name = token;
    std::string_view inline_value;
    bool has_inline = false;
    const std::size_t equals = token.find('=');
    if (equals != std::string_view::npos) {
        name = token.substr(0, equals);
        inline_value = token.substr(equals + 1);
        has_inline = true;
    }

    const OptionSpec* const spec = find(name);
    ++index_;
    if (spec == nullptr) {
        option.name = name;
        return Status::Unknown;
    }

    option.name = name;
    if (!spec->takes_value) {
        if (has_inline) {
            option.value = inline_value;
            option.has_value = true;
            return Status::UnexpectedValue;
        }
        return Status::Option;
    }

    if (has_inline) {
        option.value = inline_value;
        option.has_value = true;
        return Status::Option;
    }
    if (index_ >= argc_ || looks_like_option(std::string_view(argv_[index_]))) {
        return Status::MissingValue;
    }
    option.value = argv_[index_];
    option.has_value = true;
    ++index_;
    return Status::Option;
}

inline std::string Args::usage() const {
    std::string text;
    for (std::size_t i = 0; i < spec_count_; ++i) {
        const OptionSpec& spec = specs_[i];
        if (!text.empty()) {
            text += ", ";
        }
        text += spec.name;
        if (spec.takes_value) {
            text += ' ';
            text += spec.value_hint;
        }
    }
    return text;
}

inline const OptionSpec* Args::find(std::string_view name) const {
    for (std::size_t i = 0; i < spec_count_; ++i) {
        if (specs_[i].name == name) {
            return &specs_[i];
        }
    }
    return nullptr;
}

}  // namespace parse
