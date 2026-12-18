# 直接运行参赛程序，检查连续回合、输入边界与读表失败时的输出。
include("${CMAKE_CURRENT_LIST_DIR}/../support/test_directory.cmake")

function(run_bot program input)
    file(WRITE "${work}/input.txt" "${input}")
    execute_process(
        COMMAND "${program}"
        INPUT_FILE "${work}/input.txt"
        WORKING_DIRECTORY "${work}"
        OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result
        TIMEOUT 10 ENCODING UTF-8
    )
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "Botzone 退出异常 (${result})\n${err}")
    endif()
    set(stdout "${out}" PARENT_SCOPE)
    set(stderr "${err}" PARENT_SCOPE)
endfunction()

function(expect_error program input reason)
    run_bot("${program}" "${input}")
    if(NOT stdout MATCHES "^[{][^\r\n]*[}]\n$" OR NOT stderr MATCHES "协议错误：.*${reason}")
        message(FATAL_ERROR "预期单行错误响应及诊断 ${reason}\n${stdout}\n${stderr}")
    endif()
    string(JSON empty EQUAL "${stdout}" [[{"response":{}}]])
    if(NOT empty)
        message(FATAL_ERROR "出错时应返回空响应\n${stdout}")
    endif()
endfunction()

run_bot("${EXE}" "")
if(NOT stdout STREQUAL "" OR NOT stderr STREQUAL "")
    message(FATAL_ERROR "没有输入时应安静退出")
endif()

set(keep ">>>BOTZONE_REQUEST_KEEP_RUNNING<<<")
set(layout [[{"requests":[{"phase":"layout","color":1}]}]])
# 蓝 6 只有斜走仍有胜算。单条请求缺少 requests，不能误作首次布阵。
set(turn [=[{"phase":"move","color":1,"dice":4,"board":[[0,0,0,0,0],[0,0,2,0,0],[0,0,0,0,0],[0,0,6,-6,0],[0,0,0,0,0]]}]=])
set(reply [[{"response":{"x0":3,"y0":3,"x1":2,"y1":2}}]])

run_bot("${EXE}" "${layout}\n${turn}\n")
if(NOT stdout MATCHES "^([^\r\n]+)\n${keep}\n([^\r\n]+)\n${keep}\n$" OR NOT stderr STREQUAL "")
    message(FATAL_ERROR "布阵与走子应分别输出 JSON 和续运行标志\n${stdout}\n${stderr}")
endif()
string(JSON count LENGTH "${CMAKE_MATCH_1}" response layout)
string(JSON correct EQUAL "${CMAKE_MATCH_2}" "${reply}")
if(NOT count EQUAL 6 OR NOT correct)
    message(FATAL_ERROR "布阵或走子响应错误\n${stdout}")
endif()

# 中途启动时首帧就需要走子，历史中只取最后一条。
set(history "{\"requests\":[{\"phase\":\"layout\"},${turn}]}")
run_bot("${EXE}" "${history}\n")
if(NOT stdout MATCHES "^([^\r\n]+)\n${keep}\n$" OR NOT stderr STREQUAL "")
    message(FATAL_ERROR "从完整历史启动时没有正常回复\n${stdout}\n${stderr}")
endif()
string(JSON correct EQUAL "${CMAKE_MATCH_1}" "${reply}")
if(NOT correct)
    message(FATAL_ERROR "重启后走法错误\n${stdout}")
endif()

expect_error("${EXE}" "{\n" "JSON")

# 上限只计算 JSON 正文。末帧还可能直接遇到 EOF。
string(LENGTH "${layout}" layout_size)
math(EXPR room "1048576 - ${layout_size}")
string(REPEAT " " ${room} padding)
foreach(ending IN ITEMS "\n" "\r\n" "")
    run_bot("${EXE}" "${layout}${padding}${ending}")
    if(NOT stdout MATCHES "^[^\r\n]+\n${keep}\n$" OR NOT stderr STREQUAL "")
        message(FATAL_ERROR "恰好达到上限的布阵帧应正常响应\n${stdout}\n${stderr}")
    endif()
    expect_error("${EXE}" "${layout}${padding} ${ending}" "输入超过")
endforeach()

# 用程序副本检查缺表和坏表，保留其他测试共用的生成文件。
file(COPY "${EXE}" DESTINATION "${work}")
get_filename_component(name "${EXE}" NAME)
expect_error("${work}/${name}" "${layout}\n" "四子表")
file(MAKE_DIRECTORY "${work}/data")
file(WRITE "${work}/data/endgame4.bin" "incomplete")
expect_error("${work}/${name}" "${history}\n" "四子表")

clean_test_directory()
