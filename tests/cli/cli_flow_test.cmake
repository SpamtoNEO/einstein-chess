# 掷骰后保存，继续下到下一次人类掷骰。再次启动时给不同种子，从存档重复同一手棋。
include("${CMAKE_CURRENT_LIST_DIR}/cli_test_support.cmake")

run_cli(continued cli_flow_save.txt --seed 42 --db flow.db)
expect_output(continued "存档成功" "本局随机种子: 42" "电脑对手: 随机陪练")
string(REGEX MATCHALL "【走棋规则】" guides "${continued}")
list(LENGTH guides guide_count)
if(NOT guide_count EQUAL 3 OR continued MATCHES "命令不合法")
    message(FATAL_ERROR "主菜单、掷骰前、走子前都应能查看帮助\n${continued}")
endif()
if(NOT EXISTS "${work}/flow.db")
    message(FATAL_ERROR "存档没有写到指定位置")
endif()
run_cli(resumed cli_flow_load.txt --seed 99 --db flow.db)
expect_output(resumed "【可用存档】" "flow" "已开始游戏 (电脑对手: 随机陪练"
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

# 先取消覆盖，再从原档读回。第二局明确确认后读回新的种子。
run_cli(conflict cli_save_conflict.txt --seed 22 --db flow.db)
expect_output(conflict "存档“flow”已存在" "已取消保存" "存档成功" "感谢你的游玩")
string(REGEX MATCHALL "本局随机种子: [0-9]+" seeds "${conflict}")
if(NOT seeds STREQUAL "本局随机种子: 22;本局随机种子: 42;本局随机种子: 22;本局随机种子: 22")
    message(FATAL_ERROR "同名保存的取消或确认行为错误\n${conflict}")
endif()

# 自定义途中返回，取消限时后修正深度，再保存并从另一个 CLI 进程续玩。
run_cli(custom cli_custom_save.txt --seed 42 --db custom.db)
expect_output(custom "限时搜索受机器负载影响" "已取消限时" "固定深度" "之间的整数"
              "自定义 · 期望搜索 3 层" "存档成功")
if(custom MATCHES "起始深度")
    message(FATAL_ERROR "取消限时且没有节点预算时不应询问起始深度")
endif()
run_cli(custom_loaded cli_flow_load.txt --seed 99 --db custom.db)
expect_output(custom_loaded "自定义 · 期望搜索 3 层" "本局随机种子: 42" "电脑掷出了")

run_cli(custom_mcts cli_custom_mcts.txt --seed 42 --db custom.db)
expect_output(custom_mcts "大于 0 的有限数" "自定义 · 蒙特卡洛树搜索 40 次" "电脑掷出了")

# 生成带自选路径的真实存档，模拟换电脑后权重换了位置。
configure_file("${CMAKE_CURRENT_LIST_DIR}/../../data/ntuple_einstein.bin" "${work}/model.bin" COPYONLY)
run_cli(model cli_weights_save.txt --seed 42 --db weights.db)
expect_output(model "存档成功")
file(RENAME "${work}/model.bin" "${work}/moved.bin")
run_cli(reselect cli_weights_load.txt --seed 99 --db weights.db)
expect_output(reselect "model.bin" "已取消读档" "已开始游戏" "本局随机种子: 42" "感谢你的游玩")
if(reselect MATCHES "读档失败")
    message(FATAL_ERROR "取消或更换权重时不应尝试打开旧文件\n${reselect}")
endif()

# 先走完双方各一手。重命名和取消删除后，按列表编号读取并且只打印一次历史。
run_cli(history cli_history.txt --seed 42 --db history.db)
expect_output(history "已重命名为“new slot”" "已取消删除" "1. new slot" "【对局记录】"
              "1. 骰点 3  你 R3 (0,2)→(1,2)" "2. 骰点" "电脑 B"
              "已删除“new slot”" "没有找到任何存档" "感谢你的游玩")
string(REGEX MATCHALL "【对局记录】" records "${history}")
list(LENGTH records record_count)
if(NOT record_count EQUAL 1)
    message(FATAL_ERROR "只有读档后显示一次历史\n${history}")
endif()

# 刚删除了第一份存档。新档的 ID 已经大于 1，菜单仍从 1 开始编号。
run_cli(recreated cli_flow_save.txt --seed 42 --db history.db)
expect_output(recreated "存档成功")
run_cli(renumbered cli_flow_load.txt --seed 99 --db history.db)
expect_output(renumbered "1. flow" "本局随机种子: 42")

clean_test_directory()
