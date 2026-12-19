# A C++-only project that brings MRTKLIB in with add_subdirectory().
#
# Built by the consumer_subdir_* tests (tests/consumer/consumer_tests.cmake)
# with -DCONSUMER_MRTKLIB_DIR=<MRTKLIB tree>. Before it adds MRTKLIB it finds
# a LAPACK of its own and sets BLA_* and compiler settings; afterwards it
# checks that MRTKLIB changed none of them, defined only the library, and
# took nothing from that LAPACK.
cmake_minimum_required(VERSION 3.15)
project(consumer LANGUAGES CXX)

if(NOT CONSUMER_MRTKLIB_DIR)
    message(FATAL_ERROR "pass -DCONSUMER_MRTKLIB_DIR=<MRTKLIB source tree>")
endif()

# The parent's own LAPACK. When none is found, a stand-in target whose link
# item does not exist: linked into mrtklib, it would fail the build.
find_package(LAPACK QUIET)
if(NOT TARGET LAPACK::LAPACK)
    add_library(LAPACK::LAPACK INTERFACE IMPORTED)
    set_target_properties(LAPACK::LAPACK PROPERTIES INTERFACE_LINK_LIBRARIES consumer_no_such_lapack)
    set(LAPACK_FOUND TRUE)
    set(LAPACK_LIBRARIES consumer_no_such_lapack)
endif()
set(_lapack_found_before "${LAPACK_FOUND}")
set(_lapack_libraries_before "${LAPACK_LIBRARIES}")

# Settings of the parent that MRTKLIB must leave alone. BUILD_SHARED_LIBS
# must not turn mrtklib into a shared library either.
set(BLA_VENDOR consumer_vendor)
set(BLA_STATIC consumer_static)
set(BLA_VENDOR consumer_vendor_cache CACHE STRING "parent's choice")
set(BUILD_SHARED_LIBS ON)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DCONSUMER_PARENT_FLAG=1")
add_compile_definitions(CONSUMER_PARENT_DEFINITION=1)

set(_watch_vars
    BLA_VENDOR BLA_STATIC BLA_SIZEOF_INTEGER BUILD_SHARED_LIBS CMAKE_BUILD_TYPE
    CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_RELEASE CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_DEBUG
    CMAKE_CXX_STANDARD CMAKE_EXE_LINKER_FLAGS CMAKE_POSITION_INDEPENDENT_CODE)
foreach(_v IN LISTS _watch_vars)
    set(_before_${_v} "${${_v}}")
    set(_defined_before_${_v} FALSE)
    if(DEFINED ${_v})
        set(_defined_before_${_v} TRUE)
    endif()
    set(_cache_before_${_v} "$CACHE{${_v}}")
endforeach()
set(_watch_dir_props COMPILE_OPTIONS COMPILE_DEFINITIONS INCLUDE_DIRECTORIES LINK_OPTIONS LINK_DIRECTORIES)
foreach(_p IN LISTS _watch_dir_props)
    get_directory_property(_dir_before_${_p} ${_p})
endforeach()
get_cmake_property(_cache_before CACHE_VARIABLES)

add_subdirectory(${CONSUMER_MRTKLIB_DIR} mrtklib-build)

set(_errors "")

foreach(_v IN LISTS _watch_vars)
    set(_now_defined FALSE)
    if(DEFINED ${_v})
        set(_now_defined TRUE)
    endif()
    if(NOT "${${_v}}" STREQUAL "${_before_${_v}}" OR NOT _now_defined STREQUAL _defined_before_${_v})
        list(APPEND _errors "variable ${_v} changed: '${_before_${_v}}' -> '${${_v}}'")
    endif()
    if(NOT "$CACHE{${_v}}" STREQUAL "${_cache_before_${_v}}")
        list(APPEND _errors "cache entry ${_v} changed: '${_cache_before_${_v}}' -> '$CACHE{${_v}}'")
    endif()
endforeach()
foreach(_p IN LISTS _watch_dir_props)
    get_directory_property(_now ${_p})
    if(NOT "${_now}" STREQUAL "${_dir_before_${_p}}")
        list(APPEND _errors "directory property ${_p} changed: '${_dir_before_${_p}}' -> '${_now}'")
    endif()
endforeach()
if(NOT "${LAPACK_FOUND}" STREQUAL "${_lapack_found_before}"
   OR NOT "${LAPACK_LIBRARIES}" STREQUAL "${_lapack_libraries_before}")
    list(APPEND _errors "the parent's LAPACK_FOUND / LAPACK_LIBRARIES changed")
endif()

# New cache entries: none for BLAS/LAPACK, Python, Doxygen or the options
# that only a standalone MRTKLIB has.
get_cmake_property(_cache_after CACHE_VARIABLES)
set(_cache_new "")
foreach(_c IN LISTS _cache_after)
    if(NOT _c IN_LIST _cache_before)
        list(APPEND _cache_new ${_c})
    endif()
endforeach()
foreach(_c IN LISTS _cache_new)
    if(_c MATCHES "^(BLA_|BLAS_|LAPACK_|Python|DOXYGEN|Doxygen|BUILD_UTILS$|MRTK_TEST_TIMEOUT_SCALE$|MRTK_FUZZ_ENGINE$)")
        list(APPEND _errors "MRTKLIB added the cache entry ${_c}")
    endif()
endforeach()
string(REPLACE ";" " " _cache_new_text "${_cache_new}")
message(STATUS "cache entries added by MRTKLIB: ${_cache_new_text}")

# Only the library: no application, test, documentation, utility or fuzz
# target, and no test registered.
foreach(_t mrtk mrtk_web mrtk_doc doc mrtk_rnx2rtcm t_matrix utest_has_rs fuzz_rtcm3 consumer_abi_probe)
    if(TARGET ${_t})
        list(APPEND _errors "MRTKLIB defined the target ${_t}")
    endif()
endforeach()
get_directory_property(_mrtk_tests DIRECTORY ${CONSUMER_MRTKLIB_DIR} TESTS)
if(_mrtk_tests)
    list(APPEND _errors "MRTKLIB registered tests")
endif()

# The library target and what it passes on.
if(NOT TARGET mrtklib::mrtklib)
    list(APPEND _errors "no target mrtklib::mrtklib")
endif()
get_target_property(_type mrtklib TYPE)
if(NOT _type STREQUAL "STATIC_LIBRARY")
    list(APPEND _errors "mrtklib is ${_type}, not a static library")
endif()
# The layout macros and the switch of their check; not TRACE (private).
get_target_property(_defs mrtklib INTERFACE_COMPILE_DEFINITIONS)
string(REPLACE ";" " " _defs "${_defs}")
set(_want_defs "ENAGLO ENAGAL ENAQZS ENACMP ENAIRN NFREQ=5 NEXOBS=5 MRTK_USE_BUILD_CONFIG=1")
if(NOT _defs STREQUAL _want_defs)
    list(APPEND _errors "mrtklib passes on the definitions '${_defs}', want '${_want_defs}'")
endif()
foreach(_p INTERFACE_COMPILE_OPTIONS INTERFACE_LINK_OPTIONS)
    get_target_property(_v mrtklib ${_p})
    if(_v)
        list(APPEND _errors "mrtklib has ${_p} '${_v}'")
    endif()
endforeach()
get_target_property(_private_defs mrtklib COMPILE_DEFINITIONS)
get_target_property(_links mrtklib LINK_LIBRARIES)
get_target_property(_ilinks mrtklib INTERFACE_LINK_LIBRARIES)
string(REPLACE ";" " " _private_defs "${_private_defs}")
string(REPLACE ";" " " _links "${_links}")
string(REPLACE ";" " " _ilinks "${_ilinks}")
if(" ${_private_defs} " MATCHES " (LAPACK|MRTK_DETERMINISTIC_BLAS) ")
    list(APPEND _errors "mrtklib is compiled with ${_private_defs}")
endif()
if("${_links} ${_ilinks}" MATCHES "LAPACK|BLAS|lapack|blas|Accelerate|consumer_no_such_lapack")
    list(APPEND _errors "mrtklib links a BLAS/LAPACK: ${_links} / ${_ilinks}")
endif()

if(_errors)
    string(REPLACE ";" "\n  " _text "${_errors}")
    message(FATAL_ERROR "embedding MRTKLIB changed the parent project:\n  ${_text}")
endif()
message(STATUS "consumer checks of the embedded MRTKLIB passed")

file(GLOB CONSUMER_HEADERS ${CONSUMER_MRTKLIB_DIR}/include/mrtklib/*.h)
list(APPEND CONSUMER_HEADERS
    ${CMAKE_BINARY_DIR}/mrtklib-build/include/mrtklib/mrtk_version.h
    ${CMAKE_BINARY_DIR}/mrtklib-build/include/mrtklib/mrtk_build_config.h)
set(CONSUMER_SOURCE_INCLUDE ${CONSUMER_MRTKLIB_DIR}/include)
include(${CMAKE_CURRENT_LIST_DIR}/../consumer_targets.cmake)
