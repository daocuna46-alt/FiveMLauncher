cmake_minimum_required(VERSION 3.16)
project(FiveMLauncher LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(FiveMLauncher WIN32 src/main.cpp src/config.h)

target_link_libraries(FiveMLauncher PRIVATE shell32 advapi32)

if(MSVC)
    target_compile_options(FiveMLauncher PRIVATE /W3 /O2)
endif()
