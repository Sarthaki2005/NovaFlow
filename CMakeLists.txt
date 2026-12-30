
cmake_minimum_required(VERSION 3.14)

project(NovaFlow VERSION 2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)

find_package(Threads REQUIRED)

include(FetchContent)

FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.8.3
)

FetchContent_MakeAvailable(googlebenchmark)

add_executable(bench_pool
    src/benchmark.cpp
)

target_include_directories(bench_pool PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(bench_pool PRIVATE
    benchmark::benchmark
    Threads::Threads
)

find_package(OpenMP)

if(OpenMP_CXX_FOUND)
    target_link_libraries(bench_pool PRIVATE OpenMP::OpenMP_CXX)
endif()
