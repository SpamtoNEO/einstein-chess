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

file(MAKE_DIRECTORY "${OUTPUT_DIR}")

function(run_case name expected)
    set(output "${OUTPUT_DIR}/${name}.bin")
    file(REMOVE "${output}")
    if(name STREQUAL "help")
        set(command "${TRAINER}" --help)
    elseif(name STREQUAL "no_args")
        set(command "${TRAINER}")
    else()
        set(command "${TRAINER}" --games 1 --epochs 1 --max-plies 2 --output "${output}" ${ARGN})
    endif()
    execute_process(
        COMMAND ${command}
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
    if(NOT name STREQUAL "help" AND EXISTS "${output}")
        message(FATAL_ERROR "${name} 不应写出权重文件 ${output}")
    endif()
endfunction()

run_case(help 0)
run_case(no_args 2)
run_case(lr_nan 2 --lr nan)
run_case(epsilon_nan 2 --epsilon nan)
run_case(l2_inf 2 --l2 inf)
