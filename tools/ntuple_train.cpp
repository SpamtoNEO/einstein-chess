/// @file tools/ntuple_train.cpp
/// @brief 离线训练 n-tuple 价值网络：用期望搜索自对弈生成样本，回归最终胜负。
///
/// 训练器不属于运行时库，也不启动 Qt。权重写成带版本与 checksum 的二进制文件，
/// 由 `PlayerConfig` 选择 `EvalKind::Ntuple` 时加载。训练数据按局号切分训练/验证集，避免同一局
/// 的局面同时出现在两边。

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "ai/ai.h"
#include "ai/ntuple.h"
#include "core/board.h"
#include "core/game.h"
#include "core/game_state.h"
#include "core/rules.h"
#include "core/types.h"
#include "parse/args.h"

namespace {

struct Options {
    int games = 5000;
    std::uint32_t seed = 2026;
    int depth = 4;
    double epsilon = 0.1;
    int epochs = 3;
    double learning_rate = 0.05;
    double l2 = 1.0e-5;
    int max_plies = 160;
    int validation_every = 10;
    bool augment = true;
    bool help = false;
    std::string output;
};

struct Sample {
    core::GameState state;
    double target = 0.5;
};

bool parse_int(std::string_view text, int& value) {
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

bool parse_uint32(std::string_view text, std::uint32_t& value) {
    if (text.empty()) {
        return false;
    }
    int base = 10;
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text.remove_prefix(2);
        if (text.empty()) {
            return false;
        }
    }
    std::uint64_t parsed = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, parsed, base);
    if (result.ec != std::errc{} || result.ptr != last || parsed > 0xFFFFFFFFULL) {
        return false;
    }
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool parse_double(std::string_view text, double& value) {
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    // from_chars 接受 "nan"/"inf" 并原样产出；训练参数必须是有限值，否则一个
    // 非有限学习率会把整份权重污染成 NaN，且在保存前没有任何提示。
    return result.ec == std::errc{} && result.ptr == last && std::isfinite(value);
}

void print_usage() {
    const Options defaults;
    std::cout << "用法: einstein_train_ntuple [选项]\n\n"
              << "  --games <局数>          自对弈局数（默认 " << defaults.games << "）\n"
              << "  --seed <整数>           骰子与 AI 的基准种子，支持 0x（默认 " << defaults.seed
              << "）\n"
              << "  --depth <1-8>           生成样本用的期望搜索深度（默认 " << defaults.depth
              << "）\n"
              << "  --epsilon <0-1>         自对弈随机着法比例（默认 " << defaults.epsilon << "）\n"
              << "  --epochs <轮数>         训练轮数（默认 " << defaults.epochs << "）\n"
              << "  --lr <实数>             学习率（默认 " << defaults.learning_rate << "）\n"
              << "  --l2 <实数>             L2 正则系数（默认 " << defaults.l2 << "）\n"
              << "  --max-plies <手数>      单局手数上限（默认 " << defaults.max_plies << "）\n"
              << "  --validation-every <N>  每 N 局留一局做验证（默认 " << defaults.validation_every
              << "）\n"
              << "  --no-augment            不做转置增广\n"
              << "  --output <路径>         权重输出路径（必填，必须是尚不存在的新路径）\n"
              << "  --help                  显示本说明\n";
}

/// 本工具接受的选项清单；`parse::Args` 用它判定未知选项并拼用法提示。
constexpr std::array<parse::OptionSpec, 12> kOptionSpecs{{
    {"--help", false, ""},
    {"--no-augment", false, ""},
    {"--games", true, "<局数>"},
    {"--seed", true, "<n>"},
    {"--depth", true, "<n>"},
    {"--epsilon", true, "<实数>"},
    {"--epochs", true, "<轮数>"},
    {"--lr", true, "<实数>"},
    {"--l2", true, "<实数>"},
    {"--max-plies", true, "<手数>"},
    {"--validation-every", true, "<N>"},
    {"--output", true, "<路径>"},
}};

std::optional<Options> parse_options(int argc, char** argv) {
    Options options;
    parse::Args args(argc, argv, kOptionSpecs);
    parse::Args::Option option;
    while (true) {
        const parse::Args::Status status = args.next(option);
        if (status == parse::Args::Status::Done) {
            break;
        }
        if (status == parse::Args::Status::Positional) {
            std::cerr << "参数错误: 多余的参数 " << option.value << "\n";
            return std::nullopt;
        }
        if (status == parse::Args::Status::Unknown) {
            std::cerr << "参数错误: 未知选项 " << option.name << "（可用: " << args.usage()
                      << "）\n";
            return std::nullopt;
        }
        if (status == parse::Args::Status::UnexpectedValue) {
            std::cerr << "参数错误: " << option.name << " 不接受值\n";
            return std::nullopt;
        }
        if (status == parse::Args::Status::MissingValue) {
            std::cerr << "参数错误: " << option.name << " 需要一个值\n";
            return std::nullopt;
        }

        const std::string_view name = option.name;
        const std::string_view value = option.value;
        if (name == "--help") {
            options.help = true;
            return options;
        }
        if (name == "--no-augment") {
            options.augment = false;
            continue;
        }
        if (name == "--games") {
            if (!parse_int(value, options.games) || options.games <= 0) {
                std::cerr << "参数错误: --games 必须是正整数\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--seed") {
            if (!parse_uint32(value, options.seed)) {
                std::cerr << "参数错误: --seed 必须是 0~4294967295 的整数\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--depth") {
            if (!parse_int(value, options.depth) || options.depth < 1 || options.depth > 8) {
                std::cerr << "参数错误: --depth 必须在 1~8 之间\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--epsilon") {
            if (!parse_double(value, options.epsilon) || options.epsilon < 0.0 ||
                options.epsilon > 1.0) {
                std::cerr << "参数错误: --epsilon 必须在 0~1 之间\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--epochs") {
            if (!parse_int(value, options.epochs) || options.epochs <= 0) {
                std::cerr << "参数错误: --epochs 必须是正整数\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--lr") {
            if (!parse_double(value, options.learning_rate) || options.learning_rate <= 0.0) {
                std::cerr << "参数错误: --lr 必须是正数\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--l2") {
            if (!parse_double(value, options.l2) || options.l2 < 0.0) {
                std::cerr << "参数错误: --l2 必须是非负数\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--max-plies") {
            if (!parse_int(value, options.max_plies) || options.max_plies <= 0) {
                std::cerr << "参数错误: --max-plies 必须是正整数\n";
                return std::nullopt;
            }
            continue;
        }
        if (name == "--validation-every") {
            if (!parse_int(value, options.validation_every) || options.validation_every <= 0) {
                std::cerr << "参数错误: --validation-every 必须是正整数\n";
                return std::nullopt;
            }
            continue;
        }
        options.output = std::string(value);
        if (options.output.empty()) {
            std::cerr << "参数错误: --output 不能为空\n";
            return std::nullopt;
        }
    }
    return options;
}

core::Board::Layout random_layout(std::mt19937& rng) {
    core::Board::Layout layout{1, 2, 3, 4, 5, 6};
    std::shuffle(layout.begin(), layout.end(), rng);
    return layout;
}

core::GameState transpose_state(const core::GameState& state) {
    core::GameState transposed = state;
    for (std::size_t x = 0; x < core::Board::kSize; ++x) {
        for (std::size_t y = 0; y < core::Board::kSize; ++y) {
            transposed.board.at({y, x}) = state.board.at({x, y});
        }
    }
    return transposed;
}

double sigmoid(double value) {
    const double clamped = std::clamp(value, -30.0, 30.0);
    return 1.0 / (1.0 + std::exp(-clamped));
}

double evaluate_logit(const ai::detail::NtupleWeights& weights, const core::GameState& state) {
    if (state.current_side == core::Side::None) {
        return 0.0;
    }
    const auto indices = weights.active_indices(state);
    double sum = 0.0;
    for (std::size_t i = 0; i < indices.size(); ++i) {
        sum += static_cast<double>(
            weights.weights()[static_cast<std::size_t>(i) * ai::detail::kNtupleTableSize +
                              indices[i]]);
    }
    return sum;
}

void train_epoch(ai::detail::NtupleWeights& weights, const std::vector<Sample>& samples,
                 std::mt19937& rng, double learning_rate, double l2) {
    std::vector<std::size_t> order(samples.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::shuffle(order.begin(), order.end(), rng);

    for (const std::size_t index : order) {
        const Sample& sample = samples[index];
        if (sample.state.current_side == core::Side::None) {
            continue;
        }
        const auto indices = weights.active_indices(sample.state);
        const double prediction = sigmoid(evaluate_logit(weights, sample.state));
        const double gradient = prediction - sample.target;
        for (std::size_t i = 0; i < indices.size(); ++i) {
            float& weight =
                weights.weights()[static_cast<std::size_t>(i) * ai::detail::kNtupleTableSize +
                                  indices[i]];
            weight -= static_cast<float>(learning_rate * (gradient + l2 * weight));
        }
    }
}

struct ValidationResult {
    double loss = 0.0;
    double accuracy = 0.0;
};

ValidationResult validate(const ai::detail::NtupleWeights& weights,
                          const std::vector<Sample>& samples) {
    if (samples.empty()) {
        return {};
    }
    double loss = 0.0;
    std::size_t correct = 0;
    std::size_t decided = 0;
    for (const Sample& sample : samples) {
        const double prediction =
            std::clamp(sigmoid(evaluate_logit(weights, sample.state)), 1.0e-6, 1.0 - 1.0e-6);
        loss -= sample.target * std::log(prediction) +
                (1.0 - sample.target) * std::log(1.0 - prediction);
        // 和局的 target 是 0.5，没有"该判哪边"的答案：把它算进准确率会让
        // "全部预测成胜"看起来有一半准确率。准确率只统计非和局样本。
        if (sample.target != 0.5) {
            ++decided;
            if ((prediction >= 0.5) == (sample.target > 0.5)) {
                ++correct;
            }
        }
    }
    // decided 为 0 时（整个验证集都是和局）准确率没有定义，按 0 报。
    return {loss / static_cast<double>(samples.size()),
            decided == 0 ? 0.0 : static_cast<double>(correct) / static_cast<double>(decided)};
}

void generate_samples(const Options& options, std::vector<Sample>& train,
                      std::vector<Sample>& validation) {
    std::mt19937 rng(options.seed);
    std::uniform_real_distribution<double> chance(0.0, 1.0);
    const auto start = std::chrono::steady_clock::now();

    for (int game_index = 0; game_index < options.games; ++game_index) {
        const std::uint32_t game_seed = options.seed + static_cast<std::uint32_t>(game_index);
        core::Game game(game_seed);
        game.prepare_new_game(core::Side::Red);
        game.submit_layout(core::Side::Red, random_layout(rng));
        game.submit_layout(core::Side::Blue, random_layout(rng));
        ai::set_random_seed(game_seed);

        std::vector<Sample> game_samples;
        int plies = 0;
        while (game.get_state().winner == core::Side::None && plies < options.max_plies) {
            game.roll_dice();
            const core::GameState state = game.get_state();
            game_samples.push_back({state, 0.5});

            const core::rules::LegalMoveList moves =
                core::rules::collect_legal_moves(state.rules_view());
            if (moves.empty()) {
                break;
            }
            core::Move move = moves[0];
            if (chance(rng) < options.epsilon) {
                std::uniform_int_distribution<std::size_t> pick(0, moves.size() - 1);
                move = moves[pick(rng)];
            } else {
                ai::PlayerConfig config;
                config.use_endgame_table = false;  // 训练样本由原始竞速搜索生成。
                config.expectiminimax.max_depth = options.depth;
                move = ai::decide_move(state, config);
            }
            game.make_move(move.from, move.to);
            ++plies;
        }

        const core::Side winner = game.get_state().winner;
        for (Sample& sample : game_samples) {
            if (winner == core::Side::None) {
                sample.target = 0.5;
            } else {
                sample.target = (winner == sample.state.current_side) ? 1.0 : 0.0;
            }
        }

        const bool is_validation = (game_index % options.validation_every) == 0;
        auto& destination = is_validation ? validation : train;
        for (const Sample& sample : game_samples) {
            destination.push_back(sample);
            if (options.augment && !is_validation) {
                Sample transposed = sample;
                transposed.state = transpose_state(sample.state);
                destination.push_back(transposed);
            }
        }

        if ((game_index + 1) % 500 == 0 || game_index + 1 == options.games) {
            const auto now = std::chrono::steady_clock::now();
            const double seconds = std::chrono::duration<double>(now - start).count();
            std::cout << "生成 " << (game_index + 1) << "/" << options.games << " 局，训练样本 "
                      << train.size() << "，验证样本 " << validation.size() << "，已用 " << seconds
                      << " 秒\n";
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::optional<Options> parsed = parse_options(argc, argv);
    if (!parsed) {
        return 2;
    }
    if (parsed->help) {
        print_usage();
        return 0;
    }
    const Options& options = *parsed;

    if (options.output.empty()) {
        std::cerr << "参数错误: 必须用 --output 指定一个尚不存在的权重输出路径；"
                     "训练不会覆盖已有文件\n";
        return 2;
    }

    // 新路径也可能设置错误码。检查链接本身，避免把失效的链接当作可用文件名。
    std::error_code output_error;
    const std::filesystem::file_status output_status =
        std::filesystem::symlink_status(options.output, output_error);
    if (output_error && output_status.type() != std::filesystem::file_type::not_found) {
        std::cerr << "参数错误: 无法检查 --output 路径 " << options.output << ": "
                  << output_error.message() << "\n";
        return 2;
    }
    if (std::filesystem::exists(output_status)) {
        std::cerr << "参数错误: --output 指定的路径已存在: " << options.output
                  << "；请指定一个新的输出路径，训练不会覆盖已有文件\n";
        return 2;
    }

    // 局号 0 固定归验证集：只训练 1 局或每局都做验证时，训练集一定是空的。
    if (options.games == 1 || options.validation_every == 1) {
        std::cerr << "参数错误: 没有训练样本：--games 1 或 --validation-every 1 会把所有"
                     "对局都分给验证集\n";
        return 2;
    }

    try {
        std::vector<Sample> train;
        std::vector<Sample> validation;
        generate_samples(options, train, validation);

        std::cout << "训练样本 " << train.size() << "，验证样本 " << validation.size() << "\n";
        ai::detail::NtupleWeights weights;
        std::mt19937 rng(options.seed ^ 0x9E3779B9U);
        for (int epoch = 0; epoch < options.epochs; ++epoch) {
            const double learning_rate =
                options.learning_rate * (1.0 - 0.5 * static_cast<double>(epoch) / options.epochs);
            train_epoch(weights, train, rng, learning_rate, options.l2);
            const ValidationResult result = validate(weights, validation);
            std::cout << "第 " << (epoch + 1) << " 轮：学习率 " << learning_rate << "，验证损失 "
                      << result.loss << "，验证准确率 " << result.accuracy << "\n";
        }

        const std::filesystem::path output(options.output);
        if (output.has_parent_path()) {
            std::filesystem::create_directories(output.parent_path());
        }

        // 训练后统计每组 tuple 的非零权重比例：布局写重复或写到不可达的格子组时，
        // 该组几乎没有梯度，权重停在初值 0，推理端等于随机猜测，但训练输出看不出异常。
        const std::vector<float>& table = weights.weights();
        bool starved = false;
        for (int group = 0; group < ai::detail::kNtupleTupleCount; ++group) {
            const auto begin =
                table.begin() + static_cast<std::ptrdiff_t>(group) * ai::detail::kNtupleTableSize;
            const std::size_t nonzero = static_cast<std::size_t>(
                std::count_if(begin, begin + ai::detail::kNtupleTableSize,
                              [](float weight) { return weight != 0.0F; }));
            const double ratio = static_cast<double>(nonzero) / ai::detail::kNtupleTableSize;
            std::cout << "tuple " << group << " 非零权重 " << nonzero << "/"
                      << ai::detail::kNtupleTableSize << "（" << (ratio * 100.0) << "%）\n";
            if (ratio < 0.01) {
                starved = true;
            }
        }
        if (starved) {
            std::cerr << "警告：有 tuple 组的非零权重不足 1%，该组基本没有训练到；"
                         "检查 tuple 布局是否重复或落在不可达的格子上。\n";
        }

        weights.save(options.output);
        std::cout << "权重已写入 " << options.output << "\n";
    } catch (const std::exception& error) {
        std::cerr << "训练失败: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
