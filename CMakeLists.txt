cmake_minimum_required(VERSION 3.16)
project(can_gateway LANGUAGES C CXX)


set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra)


add_executable(can_gateway
    src/main.cpp
    src/dbc_parser.cpp
    src/socket_can.cpp
    src/rule_engine.cpp
    src/timeout_monitor.cpp
    src/eth_bridge.cpp
)

add_executable(eth_receiver
    src/eth_receiver.cpp
    src/dbc_parser.cpp
) 
target_include_directories(eth_receiver PRIVATE include)

target_include_directories(can_gateway PRIVATE include)

add_executable(test_gateway
    tests/test_gateway.cpp
    third_party/unity/src/unity.c
    src/dbc_parser.cpp
    src/rule_engine.cpp
    src/timeout_monitor.cpp
)
target_include_directories(test_gateway PRIVATE
    include
    third_party/unity/src
)
target_compile_definitions(test_gateway PRIVATE UNITY_INCLUDE_DOUBLE)
