# 输入结束和主动退出必须走各自的分支。
include("${CMAKE_CURRENT_LIST_DIR}/cli_test_support.cmake")

run_cli(eof eof_input.txt)
expect_output(eof "输入已结束，退出。")
string(REGEX MATCHALL "请选择" prompts "${eof}")
list(LENGTH prompts count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "输入结束时菜单应只出现一次\n${eof}")
endif()

run_cli(quit cli_exit_input.txt --db selected.db)
expect_output(quit "感谢你的游玩" "存档会保存在")
if(quit MATCHES "输入已结束" OR NOT EXISTS "${work}/selected.db")
    message(FATAL_ERROR "主动退出分支或指定存档路径异常\n${quit}")
endif()

clean_test_directory()
