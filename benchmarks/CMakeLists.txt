# 日常构建同时检查两个工具。CTest 用小样本验证输入和报告，不设速度门槛。
add_executable(einstein_benchmark ai_benchmark.cpp)
target_link_libraries(einstein_benchmark PRIVATE
    einstein_ai einstein_core einstein_parse einstein_warnings)

add_executable(einstein_match ai_match.cpp match_options.cpp match_report.cpp)
target_link_libraries(einstein_match PRIVATE
    einstein_ai einstein_core einstein_parse einstein_warnings)
