# 协议头文件公开 JSON 类型。棋盘和 AI 只在实现中使用。
add_library(einstein_botzone_protocol STATIC botzone_protocol.cpp)
target_include_directories(einstein_botzone_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/third_party
)
target_link_libraries(einstein_botzone_protocol PRIVATE einstein_core einstein_ai einstein_warnings)

add_executable(einstein_botzone main_botzone.cpp)
target_link_libraries(einstein_botzone PRIVATE einstein_botzone_protocol einstein_warnings)
