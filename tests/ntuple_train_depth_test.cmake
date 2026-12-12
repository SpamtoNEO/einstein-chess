# 训练器回归：--depth 必须真正改变自对弈决策，否则输出权重会完全相同。
#
# 用法：cmake -DTRAINER=<einstein_train_ntuple> -DOUTPUT_DIR=<目录>
#            -P ntuple_train_depth_test.cmake
#
# 只跑两局、一个 epoch，比较 depth 1 与 depth 2 的权重 SHA-256。这个用例不验证棋力，
# 只防止 --depth 再次变成“解析了但没用”的死参数；选浅深度是为了让用例在几十秒内跑完。

if(NOT DEFINED TRAINER OR NOT DEFINED OUTPUT_DIR)
    message(FATAL_ERROR "ntuple_train_depth_test.cmake requires -DTRAINER=<path> and -DOUTPUT_DIR=<dir>")
endif()

file(MAKE_DIRECTORY "${OUTPUT_DIR}")

string(RANDOM LENGTH 16 run_id)
foreach(depth 1 2)
    set(output "${OUTPUT_DIR}/depth_${depth}_${run_id}.bin")
    execute_process(
        COMMAND "${TRAINER}"
                --games 2
                --epochs 1
                --depth ${depth}
                --validation-every 99
                --max-plies 24
                --output "${output}"
        RESULT_VARIABLE train_result
        OUTPUT_VARIABLE train_stdout
        ERROR_VARIABLE train_stderr
        TIMEOUT 60
        ENCODING UTF-8
    )
    if(NOT train_result STREQUAL "0")
        message(FATAL_ERROR
            "训练器 --depth ${depth} 失败（result='${train_result}'）。\n"
            "stdout:\n${train_stdout}\nstderr:\n${train_stderr}")
    endif()
    if(NOT EXISTS "${output}")
        message(FATAL_ERROR "训练器 --depth ${depth} 未生成 ${output}")
    endif()
    file(SHA256 "${output}" depth_${depth}_hash)
    file(REMOVE "${output}")
endforeach()

if(depth_1_hash STREQUAL depth_2_hash)
    message(FATAL_ERROR
        "--depth 未生效：depth 1 与 depth 2 的权重 SHA-256 相同（${depth_1_hash}）")
endif()
