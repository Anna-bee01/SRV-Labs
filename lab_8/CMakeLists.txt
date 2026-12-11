cmake_minimum_required(VERSION 3.20)
project(lab_8 CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

add_executable(lab_8 lab_8.cpp)
target_link_libraries(lab_8 PRIVATE Threads::Threads)