cmake_minimum_required(VERSION 3.22.1)
project("aether")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(aether SHARED aether_jni.cpp)

target_compile_options(aether PRIVATE -O2 -Wall)
target_link_libraries(aether log)
