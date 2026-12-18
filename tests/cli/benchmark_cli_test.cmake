# 非法参数应在启动基准前被拒绝，不能混入搜索过程中的运行错误。
function(expect_invalid option value)
    execute_process(
        COMMAND "${EXE}" "${option}" "${value}" ${ARGN}
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error
        TIMEOUT 5 ENCODING UTF-8)
    if(NOT result STREQUAL "2" OR NOT error MATCHES "${option}" OR output)
        message(FATAL_ERROR "${option} ${value} 未被正确拒绝（${result}）\n${output}\n${error}")
    endif()
endfunction()

expect_invalid(--min-depth 5 --depth 3)
expect_invalid(--depth 0)
expect_invalid(--node-budget 1000000001)
expect_invalid(--time-budget 86400001)

# 允许不设深度上限，实际工作量由很小的节点预算限制。
execute_process(
    COMMAND "${EXE}" --depth 0 --node-budget 2 --repeats 5
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error
    TIMEOUT 10 ENCODING UTF-8)
if(NOT result STREQUAL "0" OR NOT output MATCHES "opening .*nodes=2 depth=0")
    message(FATAL_ERROR "小预算基准执行异常（${result}）\n${output}\n${error}")
endif()
