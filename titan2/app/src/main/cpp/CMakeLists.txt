cmake_minimum_required(VERSION 3.22.1)
project("blackhand")

add_library(blackhand_core SHARED native-lib.cpp)
target_link_libraries(blackhand_core android log)
