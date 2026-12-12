# 训练器参数回归：帮助与非法参数必须返回可区分的退出码，且不写出模型。
#
# 用法：cmake -DTRAINER=<einstein_train_ntuple> -DOUTPUT_DIR=<目录>
#            -P ntuple_train_validation_test.cmake
#
# `--help` 是成功请求（退出 0）；无参数与非法参数是用法错误（退出 2）。
# `--lr nan` / `--epsilon nan` / `--l2 inf` 必须被拒绝：from_chars 会把它们解析成
# 非有限 double，若直接进入训练会把整份权重污染成 NaN。

if(NOT DEFINED TRAINER OR NOT DEFINED OUTPUT_DIR)
    message(FATAL_ERROR "ntuple_train_validation_test.cmake requires -DTRAINER=<path> and -DOUTPUT_DIR=<dir>")
endif()

# 即使旧版训练器误用默认路径，也只能写到本次测试的目录。
string(RANDOM LENGTH 16 run_id)
set(work "${OUTPUT_DIR}/run-${run_id}")
file(MAKE_DIRECTORY "${work}/data")
set(bundled "${work}/data/ntuple_einstein_v3.bin")
file(WRITE "${bundled}" "original model")

function(run_case name expected)
    execute_process(
        COMMAND "${TRAINER}" ${ARGN}
        WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
        TIMEOUT 10
        ENCODING UTF-8
    )
    if(NOT result STREQUAL expected)
        message(FATAL_ERROR
            "${name} 退出码应为 ${expected}，实际为 '${result}'。\n"
            "stdout:\n${stdout}\nstderr:\n${stderr}")
    endif()
    file(READ "${bundled}" contents)
    if(NOT contents STREQUAL "original model" OR EXISTS "${work}/trial.bin")
        message(FATAL_ERROR "${name} 修改了原有权重或写出了新文件")
    endif()
endfunction()

set(short_run --games 2 --depth 1 --epochs 1 --max-plies 2)
run_case(help 0 --help)
run_case(no_args 2)
run_case(missing_output 2 ${short_run})
run_case(existing_model 2 ${short_run} --output "${bundled}")
run_case(directory 2 ${short_run} --output data)
run_case(one_game 2 --games 1 --depth 1 --output trial.bin)
run_case(validation_only 2 ${short_run} --validation-every 1 --output trial.bin)
run_case(lr_nan 2 ${short_run} --output trial.bin --lr nan)
run_case(epsilon_nan 2 ${short_run} --output trial.bin --epsilon nan)
run_case(l2_inf 2 ${short_run} --output trial.bin --l2 inf)
# 同名的临时文件属于其他写入者，保存失败时也要保留。
file(WRITE "${work}/trial.bin.tmp" "other writer")
run_case(busy_path 1 ${short_run} --output trial.bin)
file(READ "${work}/trial.bin.tmp" staging)
if(NOT staging STREQUAL "other writer")
    message(FATAL_ERROR "修改了已有的临时文件")
endif()
file(REMOVE_RECURSE "${work}")
