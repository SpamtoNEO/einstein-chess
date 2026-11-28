# CLI 参数错误回归：未知参数、--db 缺值、--seed 缺值都必须以退出码 2 结束，
# 并在 stderr 里说清缺的是什么，而不是继续进入菜单等待输入。
#
# 用法：cmake -DEXE=<einstein_cli> -P cli_args_test.cmake
#
# 三个分支都在打开存档库之前返回，因此不需要输入文件，也不会留下数据库文件。

if(NOT DEFINED EXE)
    message(FATAL_ERROR "cli_args_test.cmake requires -DEXE=<path>")
endif()

# 公共断言：退出码必须是 2，stderr 必须包含能定位分支的那一句。
# 只比对关键字而不是整段文案，允许措辞微调而不必同步测试。
function(expect_bad_args case_name expected_text)
    execute_process(
        COMMAND "${EXE}" ${ARGN}
        OUTPUT_VARIABLE cli_stdout
        ERROR_VARIABLE cli_stderr
        RESULT_VARIABLE cli_result
        TIMEOUT 20
        # 与其它 CLI 用例一致：显式按 UTF-8 解码，避免控制台代码页干扰中文断言。
        ENCODING UTF-8
    )

    if(NOT cli_result STREQUAL "2")
        message(FATAL_ERROR
            "[${case_name}] expected exit code 2, got '${cli_result}'.\n"
            "stdout:\n${cli_stdout}\nstderr:\n${cli_stderr}")
    endif()

    string(FIND "${cli_stderr}" "${expected_text}" hit)
    if(hit EQUAL -1)
        message(FATAL_ERROR
            "[${case_name}] stderr did not mention '${expected_text}'.\n"
            "stderr:\n${cli_stderr}")
    endif()

    string(FIND "${cli_stdout}" "请选择" menu)
    if(NOT menu EQUAL -1)
        message(FATAL_ERROR
            "[${case_name}] argument error still entered the menu.\n"
            "stdout:\n${cli_stdout}")
    endif()
endfunction()

expect_bad_args(unknown-arg "未知参数" --bogus)
expect_bad_args(db-missing-value "需要一个存档文件路径" --db)
expect_bad_args(seed-missing-value "--seed 需要一个" --seed)

message(STATUS "cli_args: three argument errors exit 2 with a readable reason")
