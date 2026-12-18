# 损坏的存档表应报错并回到菜单，玩家仍然可以正常退出。
include("${CMAKE_CURRENT_LIST_DIR}/cli_test_support.cmake")

prepare_save(einstein_save.db)
run_cli(output cli_broken_db_input.txt)
expect_output(output "读取存档列表失败:" "感谢你的游玩")
if(output MATCHES "没有找到任何存档")
    message(FATAL_ERROR "存档损坏被误报成没有存档\n${output}")
endif()

clean_test_directory()
