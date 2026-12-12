# AI benchmark：只依赖 core/ai，不依赖 Qt，也不注册成 CTest 用例。
# 目标随日常构建一起编译，保证接口变动时能及时发现；是否运行由开发者手动决定。
add_executable(einstein_benchmark ai_benchmark.cpp)
target_link_libraries(einstein_benchmark PRIVATE einstein_ai einstein_core einstein_parse einstein_warnings)

# AI 棋力匹配：同一次构建内两档的配对赛，输出胜率与置信区间；不注册 CTest。
add_executable(einstein_match ai_match.cpp match_options.cpp match_report.cpp)
target_link_libraries(einstein_match PRIVATE einstein_ai einstein_core einstein_parse einstein_warnings)
