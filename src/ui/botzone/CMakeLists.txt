# 协议接口接受 JSON 消息和本回合的 AI 配置。
add_library(einstein_botzone_protocol STATIC botzone_protocol.cpp)
target_include_directories(einstein_botzone_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/third_party
)
target_link_libraries(einstein_botzone_protocol PUBLIC einstein_ai PRIVATE einstein_warnings)

add_executable(einstein_botzone main_botzone.cpp)
target_link_libraries(einstein_botzone PRIVATE einstein_botzone_protocol einstein_warnings)
