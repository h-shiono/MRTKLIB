# A C++-only project that brings MRTKLIB in with FetchContent.
#
# The declaration is the one docs/guide/library.md shows. The
# consumer_fetchcontent test sets FETCHCONTENT_SOURCE_DIR_MRTKLIB to the
# MRTKLIB tree under test and FETCHCONTENT_FULLY_DISCONNECTED=ON, so nothing
# is downloaded.
cmake_minimum_required(VERSION 3.15)
project(consumer LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(mrtklib
    GIT_REPOSITORY https://github.com/h-shiono/MRTKLIB.git
    GIT_TAG        v0.7.20
)
FetchContent_MakeAvailable(mrtklib)

file(GLOB CONSUMER_HEADERS ${mrtklib_SOURCE_DIR}/include/mrtklib/*.h)
list(APPEND CONSUMER_HEADERS
    ${mrtklib_BINARY_DIR}/include/mrtklib/mrtk_version.h
    ${mrtklib_BINARY_DIR}/include/mrtklib/mrtk_build_config.h)
set(CONSUMER_SOURCE_INCLUDE ${mrtklib_SOURCE_DIR}/include)
include(${CMAKE_CURRENT_LIST_DIR}/../consumer_targets.cmake)
