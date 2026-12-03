# 离线工具：n-tuple 训练器。它不链接 Qt，也不进入运行时库。
add_executable(einstein_train_ntuple ntuple_train.cpp)
target_link_libraries(einstein_train_ntuple PRIVATE einstein_ai einstein_core einstein_parse einstein_warnings)
