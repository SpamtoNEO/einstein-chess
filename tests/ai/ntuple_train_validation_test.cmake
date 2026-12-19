# 用模拟的已有权重验证错误参数和同名输出都不会覆盖模型。
include("${CMAKE_CURRENT_LIST_DIR}/../support/test_directory.cmake")

file(MAKE_DIRECTORY "${work}/data")
set(bundled "${work}/data/ntuple_einstein.bin")
file(WRITE "${bundled}" "original model")

function(run_case name expected)
    execute_process(
        COMMAND "${EXE}" ${ARGN}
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
    set(train_stdout "${stdout}" PARENT_SCOPE)
    set(train_stderr "${stderr}" PARENT_SCOPE)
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
run_case(overflow 1 --games 2 --depth 1 --epochs 1 --lr 1e50 --output trial.bin)
if(NOT train_stderr MATCHES "权重更新超出" OR train_stdout MATCHES "验证损失|验证准确率")
    message(FATAL_ERROR "更新越界应在验证前报错\n${train_stdout}\n${train_stderr}")
endif()
run_case(all_draws 0 --games 2 --depth 1 --epochs 1 --max-plies 1 --output draws.bin)
if(NOT train_stdout MATCHES "验证损失 .*验证准确率 无已决样本" OR NOT EXISTS "${work}/draws.bin")
    message(FATAL_ERROR "全和局可以计算损失，胜负准确率没有定义\n${train_stdout}")
endif()
# 同名的临时文件属于其他写入者，保存失败时也要保留。
file(WRITE "${work}/trial.bin.tmp" "other writer")
run_case(busy_path 1 ${short_run} --output trial.bin)
file(READ "${work}/trial.bin.tmp" staging)
if(NOT staging STREQUAL "other writer")
    message(FATAL_ERROR "修改了已有的临时文件")
endif()
clean_test_directory()
