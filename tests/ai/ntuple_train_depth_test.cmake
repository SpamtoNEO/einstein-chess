# 在相同的种子下比较两个浅层搜索的训练结果，防止 --depth 只被解析却没生效。
include("${CMAKE_CURRENT_LIST_DIR}/../support/test_directory.cmake")

foreach(depth 1 2)
    set(output "${work}/训练 ♞/深度 ${depth}.bin")
    execute_process(
        COMMAND "${EXE}"
                --games 2
                --epochs 1
                --depth ${depth}
                --validation-every 99
                --max-plies 24
                --output "${output}"
        WORKING_DIRECTORY "${work}"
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
endforeach()

if(depth_1_hash STREQUAL depth_2_hash)
    message(FATAL_ERROR
        "--depth 未生效：depth 1 与 depth 2 的权重 SHA-256 相同（${depth_1_hash}）")
endif()

clean_test_directory()
