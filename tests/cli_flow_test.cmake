# 掷骰后保存，继续下到下一次人类掷骰。再次启动时给不同种子，从存档重复同一手棋。
include("${CMAKE_CURRENT_LIST_DIR}/cli_test_support.cmake")

run_cli(continued cli_flow_save.txt --seed 42 --db flow.db)
expect_output(continued "存档成功" "本局随机种子: 42" "电脑算法: 随机")
if(NOT EXISTS "${work}/flow.db")
    message(FATAL_ERROR "存档没有写到指定位置")
endif()
run_cli(resumed cli_flow_load.txt --seed 99 --db flow.db)
expect_output(resumed "【可用存档】" "flow" "已开始游戏 (电脑算法: 随机"
              "本局随机种子: 42" "【当前棋盘】" "R1")
if(resumed MATCHES "没有找到任何存档")
    message(FATAL_ERROR "读档时误报空列表")
endif()

# 三次分别是保存时的点数、电脑的下一掷、回到人类后的下一掷。
foreach(path IN ITEMS continued resumed)
    string(REGEX MATCHALL "(你|电脑)掷出了: [1-6]" rolls_${path} "${${path}}")
    if(NOT rolls_${path} MATCHES "^你掷出了: [1-6];电脑掷出了: [1-6];你掷出了: [1-6]$")
        message(FATAL_ERROR "${path} 没有完成预期的三个掷骰阶段\n${${path}}")
    endif()
endforeach()
if(NOT rolls_continued STREQUAL rolls_resumed)
    message(FATAL_ERROR "读档改变了骰序\n${rolls_continued}\n${rolls_resumed}")
endif()

clean_test_directory()
