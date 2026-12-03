cmake_minimum_required(VERSION 3.20)
project(lab_7 CXX)

set(CMAKE_CXX_STANDARD 17)

set(WS2_LIB "ws2_32.lib")

add_executable(UDP_Server udp_server.cpp)
target_link_libraries(UDP_Server PRIVATE ${WS2_LIB})

add_executable(UDP_Client udp_client.cpp)
target_link_libraries(UDP_Client PRIVATE ${WS2_LIB})

add_executable(TCP_Server tcp_server.cpp)
target_link_libraries(TCP_Server PRIVATE ${WS2_LIB})

add_executable(TCP_Client tcp_client.cpp)
target_link_libraries(TCP_Client PRIVATE ${WS2_LIB})