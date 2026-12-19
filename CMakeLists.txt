cmake_minimum_required(VERSION 3.10)
project(mips_decoder C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(decoder decoder.c)
if(NOT MSVC)
  target_compile_options(decoder PRIVATE -Wall -Wextra)
endif()

enable_testing()
add_test(NAME regression COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_tests.sh)
