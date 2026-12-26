cmake_minimum_required(VERSION 3.22)
project(MyshkinLabsAudio LANGUAGES C CXX)

option(MYSHKIN_BUILD_TESTS "Also build the test programs" OFF)

include(cmake/MyshkinDependencies.cmake)

add_subdirectory(guitarack)
add_subdirectory(starlooper)
add_subdirectory(white-nights)
add_subdirectory(the-double)
add_subdirectory(demons)
add_subdirectory(underground)

if(MYSHKIN_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
